// pxb_voxel.cpp - pure-CPU voxel camera, face-culled mesher, and software renderer.
#include "pxb_voxel.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_set>
#include <vector>

namespace pxb {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr uint64_t kMaxDenseCells = 32000000ULL;

// Face index convention: 0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z.
constexpr int kFaceDx[6] = { 1, -1,  0,  0,  0,  0};
constexpr int kFaceDy[6] = { 0,  0,  1, -1,  0,  0};
constexpr int kFaceDz[6] = { 0,  0,  0,  0,  1, -1};
constexpr float kFaceStep[6] = { 0.89f, 0.83f, 0.85f, 0.95f, 1.00f, 0.72f };

// CCW outward quad corner offsets for voxel [x,x+1] x [y,y+1] x [z,z+1].
// Side faces (0..3) keep v0,v1 at z and v2,v3 at z+1 for O(1) Z-run merging.
constexpr float kQuadVerts[6][4][3] = {
    // 0: +X
    { {1,0,0}, {1,1,0}, {1,1,1}, {1,0,1} },
    // 1: -X
    { {0,1,0}, {0,0,0}, {0,0,1}, {0,1,1} },
    // 2: +Y
    { {1,1,0}, {0,1,0}, {0,1,1}, {1,1,1} },
    // 3: -Y
    { {0,0,0}, {1,0,0}, {1,0,1}, {0,0,1} },
    // 4: +Z
    { {0,0,1}, {1,0,1}, {1,1,1}, {0,1,1} },
    // 5: -Z
    { {0,1,0}, {1,1,0}, {1,0,0}, {0,0,0} },
};

inline void norm3(float v[3]) {
    const float len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len > 1e-8f) {
        v[0] /= len;
        v[1] /= len;
        v[2] /= len;
    }
}

void scene_bounds_f(const VoxelScene& scene, float bmin[3], float bmax[3]) {
    if (scene.bounds_valid) {
        bmin[0] = (float)scene.min_x;
        bmin[1] = (float)scene.min_y;
        bmin[2] = (float)scene.min_z;
        bmax[0] = (float)scene.max_x + 1.0f;
        bmax[1] = (float)scene.max_y + 1.0f;
        bmax[2] = (float)scene.max_z + 1.0f;
    } else {
        bmin[0] = 0.0f;
        bmin[1] = 0.0f;
        bmin[2] = 0.0f;
        bmax[0] = (float)std::max(1, scene.width);
        bmax[1] = (float)std::max(1, scene.height);
        bmax[2] = (float)std::max(1, scene.depth);
    }
}

void default_iso_angles(const VoxelScene& scene, float& yaw, float& pitch) {
    if (scene.is_25d) {
        if (scene.source_plane == "front" || scene.main_face == "front") {
            yaw = 16.0f * kDegToRad;
            pitch = 14.0f * kDegToRad;
        } else {
            yaw = 28.0f * kDegToRad;
            pitch = 42.0f * kDegToRad;
        }
    } else {
        yaw = 20.0f * kDegToRad;
        pitch = 16.0f * kDegToRad;
    }
}

struct VoxelKey {
    int32_t x = 0;
    int32_t y = 0;
    int32_t z = 0;
    bool operator==(const VoxelKey& o) const {
        return x == o.x && y == o.y && z == o.z;
    }
};

struct VoxelKeyHash {
    size_t operator()(const VoxelKey& k) const {
        uint64_t h = (uint32_t)k.x;
        h = (h * 0x9E3779B185EBCA87ULL) ^ ((uint32_t)k.y + 0x9E3779B97F4A7C15ULL);
        h = (h * 0xC2B2AE3D27D4EB4FULL) ^ ((uint32_t)k.z + 0x165667B19E3779F9ULL);
        h ^= h >> 30;
        h *= 0xBF58476D1CE4E5B9ULL;
        h ^= h >> 27;
        return (size_t)h;
    }
};

struct Occupancy {
    bool use_dense = false;
    int32_t ox = 0, oy = 0, oz = 0;
    int64_t sx = 0, sy = 0, sz = 0;
    std::vector<uint64_t> bits;
    std::unordered_set<VoxelKey, VoxelKeyHash> sparse;

    void init(int32_t min_x, int32_t min_y, int32_t min_z,
              int32_t max_x, int32_t max_y, int32_t max_z) {
        const int64_t dx = (int64_t)max_x - (int64_t)min_x + 3;
        const int64_t dy = (int64_t)max_y - (int64_t)min_y + 3;
        const int64_t dz = (int64_t)max_z - (int64_t)min_z + 3;
        ox = min_x - 1;
        oy = min_y - 1;
        oz = min_z - 1;
        sx = dx;
        sy = dy;
        sz = dz;
        use_dense = false;
        if (dx > 0 && dy > 0 && dz > 0) {
            // Check dx * dy * dz <= kMaxDenseCells without overflow.
            if ((uint64_t)dx <= kMaxDenseCells &&
                (uint64_t)dy <= kMaxDenseCells / (uint64_t)dx &&
                (uint64_t)dz <= kMaxDenseCells / ((uint64_t)dx * (uint64_t)dy)) {
                const uint64_t total = (uint64_t)dx * (uint64_t)dy * (uint64_t)dz;
                bits.assign((size_t)((total + 63ULL) >> 6), 0ULL);
                use_dense = true;
            }
        }
    }

    inline bool has(int32_t x, int32_t y, int32_t z) const {
        if (use_dense) {
            const int64_t ix = (int64_t)x - (int64_t)ox;
            const int64_t iy = (int64_t)y - (int64_t)oy;
            const int64_t iz = (int64_t)z - (int64_t)oz;
            if (ix < 0 || ix >= sx || iy < 0 || iy >= sy || iz < 0 || iz >= sz)
                return false;
            const uint64_t idx = ((uint64_t)ix * (uint64_t)sy + (uint64_t)iy) * (uint64_t)sz + (uint64_t)iz;
            return (bits[(size_t)(idx >> 6)] & (1ULL << (idx & 63U))) != 0;
        }
        return sparse.find({x, y, z}) != sparse.end();
    }

    // Returns true if inserted (was not previously set).
    inline bool set(int32_t x, int32_t y, int32_t z) {
        if (use_dense) {
            const int64_t ix = (int64_t)x - (int64_t)ox;
            const int64_t iy = (int64_t)y - (int64_t)oy;
            const int64_t iz = (int64_t)z - (int64_t)oz;
            if (ix < 0 || ix >= sx || iy < 0 || iy >= sy || iz < 0 || iz >= sz)
                return false;
            const uint64_t idx = ((uint64_t)ix * (uint64_t)sy + (uint64_t)iy) * (uint64_t)sz + (uint64_t)iz;
            uint64_t& word = bits[(size_t)(idx >> 6)];
            const uint64_t mask = 1ULL << (idx & 63U);
            if (word & mask) return false;
            word |= mask;
            return true;
        }
        return sparse.insert({x, y, z}).second;
    }
};

struct ActiveLayer {
    const VoxelLayerData* src = nullptr;
    float opacity = 1.0f;
};

struct ResolvedVoxels {
    std::vector<Voxel> opaque;
    std::vector<Voxel> trans;
    Occupancy opaque_occ;
    int32_t min_x = 0, min_y = 0, min_z = 0;
    int32_t max_x = 0, max_y = 0, max_z = 0;
    bool has_bounds = false;
    bool multi_layer = false;
    size_t total_visible = 0;
};

void resolve_frame_voxels(const VoxelScene& scene, int frame_idx,
                          const std::vector<bool>* layer_vis,
                          ResolvedVoxels& res) {
    res = ResolvedVoxels{};
    if (frame_idx < 0 || frame_idx >= (int)scene.frames.size()) return;
    const VoxelFrameData& frame = scene.frames[frame_idx];

    std::vector<ActiveLayer> layers;
    layers.reserve(frame.layers.size());
    for (size_t l = 0; l < frame.layers.size(); ++l) {
        const VoxelLayerData& ly = frame.layers[l];
        if (ly.is_group) continue;
        const bool vis = (layer_vis && l < layer_vis->size())
                             ? (*layer_vis)[l]
                             : ly.visible;
        if (!vis) continue;
        const float op = std::clamp(ly.opacity, 0.0f, 1.0f);
        if (op <= 0.0f) continue;

        const VoxelLayerData* src_ly = &ly;
        int hops = 0;
        while (src_ly->ref_frame >= 0 && hops < 4) {
            const int rf = src_ly->ref_frame;
            if (rf < 0 || rf >= (int)scene.frames.size() ||
                l >= scene.frames[rf].layers.size()) {
                src_ly = nullptr;
                break;
            }
            src_ly = &scene.frames[rf].layers[l];
            ++hops;
        }
        if (!src_ly || src_ly->voxels.empty()) continue;
        layers.push_back({src_ly, op});
    }
    if (layers.empty()) return;

    size_t total_raw = 0;
    bool first = true;
    int32_t min_x = 0, min_y = 0, min_z = 0;
    int32_t max_x = 0, max_y = 0, max_z = 0;
    for (const auto& al : layers) {
        total_raw += al.src->voxels.size();
        for (const auto& v : al.src->voxels) {
            if (first) {
                min_x = max_x = v.x;
                min_y = max_y = v.y;
                min_z = max_z = v.z;
                first = false;
            } else {
                min_x = std::min(min_x, v.x);
                min_y = std::min(min_y, v.y);
                min_z = std::min(min_z, v.z);
                max_x = std::max(max_x, v.x);
                max_y = std::max(max_y, v.y);
                max_z = std::max(max_z, v.z);
            }
        }
    }
    if (first) return;

    res.min_x = min_x; res.min_y = min_y; res.min_z = min_z;
    res.max_x = max_x; res.max_y = max_y; res.max_z = max_z;
    res.has_bounds = true;
    res.multi_layer = (layers.size() > 1);

    res.opaque_occ.init(min_x, min_y, min_z, max_x, max_y, max_z);
    Occupancy seen;
    if (res.multi_layer)
        seen.init(min_x, min_y, min_z, max_x, max_y, max_z);

    res.opaque.reserve(total_raw);
    if (!res.opaque_occ.use_dense) res.opaque_occ.sparse.reserve(total_raw);
    if (res.multi_layer && !seen.use_dense) seen.sparse.reserve(total_raw);

    // Traverse top-to-bottom so higher visible layers win overlapping positions.
    // Only opaque voxels populate opaque_occ for neighbor culling.
    for (size_t i = layers.size(); i-- > 0;) {
        const ActiveLayer& al = layers[i];
        const bool full_op = (al.opacity >= 0.999f);
        for (const auto& v : al.src->voxels) {
            const uint8_t raw_a = (uint8_t)((v.rgba >> 24) & 0xFFu);
            if (raw_a == 0) continue;
            const uint8_t eff_a = full_op ? raw_a : (uint8_t)(raw_a * al.opacity + 0.5f);
            if (eff_a == 0) continue;
            if (res.multi_layer && !seen.set(v.x, v.y, v.z)) continue;
            const uint32_t col = (v.rgba & 0x00FFFFFFu) | ((uint32_t)eff_a << 24);
            if (eff_a == 255) {
                if (!res.multi_layer && !res.opaque_occ.set(v.x, v.y, v.z)) continue;
                if (res.multi_layer) res.opaque_occ.set(v.x, v.y, v.z);
                res.opaque.push_back({v.x, v.y, v.z, col});
            } else {
                res.trans.push_back({v.x, v.y, v.z, col});
            }
        }
    }
    res.total_visible = res.opaque.size() + res.trans.size();
}

struct FaceBucket {
    std::vector<VoxelVertex> verts;
    int32_t last_x = 0;
    int32_t last_y = 0;
    int32_t last_z_end = 0;
    uint32_t last_rgba = 0;
    bool has_last = false;
};

inline void emit_quad(FaceBucket& bucket, int face_idx,
                      int32_t x, int32_t y, int32_t z, uint32_t rgba,
                      bool merge_z) {
    if (merge_z && bucket.has_last &&
        bucket.last_x == x && bucket.last_y == y &&
        bucket.last_z_end == z && bucket.last_rgba == rgba) {
        const size_t n = bucket.verts.size();
        bucket.verts[n - 2].z += 1.0f;
        bucket.verts[n - 1].z += 1.0f;
        bucket.last_z_end += 1;
        return;
    }
    const uint8_t r = (uint8_t)(rgba & 0xFFu);
    const uint8_t g = (uint8_t)((rgba >> 8) & 0xFFu);
    const uint8_t b = (uint8_t)((rgba >> 16) & 0xFFu);
    const uint8_t a = (uint8_t)((rgba >> 24) & 0xFFu);
    const float fx = (float)x;
    const float fy = (float)y;
    const float fz = (float)z;
    for (int k = 0; k < 4; ++k) {
        bucket.verts.push_back({
            fx + kQuadVerts[face_idx][k][0],
            fy + kQuadVerts[face_idx][k][1],
            fz + kQuadVerts[face_idx][k][2],
            r, g, b, a
        });
    }
    if (merge_z) {
        bucket.last_x = x;
        bucket.last_y = y;
        bucket.last_z_end = z + 1;
        bucket.last_rgba = rgba;
        bucket.has_last = true;
    }
}

inline void mul_mat4(const float a[16], const float b[16], float out[16]) {
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 4; ++r) {
            out[c * 4 + r] =
                a[0 * 4 + r] * b[c * 4 + 0] +
                a[1 * 4 + r] * b[c * 4 + 1] +
                a[2 * 4 + r] * b[c * 4 + 2] +
                a[3 * 4 + r] * b[c * 4 + 3];
        }
    }
}

inline float edge_fn(float ax, float ay, float bx, float by, float px, float py) {
    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
}

void raster_tri(uint8_t* pixels, float* zbuf, int w, int h,
                const float p0[3], const float p1[3], const float p2[3],
                uint8_t r, uint8_t g, uint8_t b, uint8_t a, bool blend) {
    const float area = edge_fn(p0[0], p0[1], p1[0], p1[1], p2[0], p2[1]);
    if (fabsf(area) < 1e-6f) return;
    const float sign = (area > 0.0f) ? 1.0f : -1.0f;
    const float inv_area = 1.0f / fabsf(area);

    int min_x = std::max(0, (int)floorf(std::min({p0[0], p1[0], p2[0]})));
    int max_x = std::min(w - 1, (int)ceilf(std::max({p0[0], p1[0], p2[0]})));
    int min_y = std::max(0, (int)floorf(std::min({p0[1], p1[1], p2[1]})));
    int max_y = std::min(h - 1, (int)ceilf(std::max({p0[1], p1[1], p2[1]})));

    for (int py = min_y; py <= max_y; ++py) {
        const float cy = (float)py + 0.5f;
        for (int px = min_x; px <= max_x; ++px) {
            const float cx = (float)px + 0.5f;
            const float w0 = edge_fn(p1[0], p1[1], p2[0], p2[1], cx, cy) * sign;
            const float w1 = edge_fn(p2[0], p2[1], p0[0], p0[1], cx, cy) * sign;
            const float w2 = edge_fn(p0[0], p0[1], p1[0], p1[1], cx, cy) * sign;
            if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f) continue;
            const float z = (w0 * p0[2] + w1 * p1[2] + w2 * p2[2]) * inv_area;
            const size_t idx = (size_t)py * (size_t)w + (size_t)px;
            if (z <= zbuf[idx]) continue;
            uint8_t* dst = pixels + idx * 4u;
            if (!blend) {
                zbuf[idx] = z;
                dst[0] = r; dst[1] = g; dst[2] = b; dst[3] = 255;
            } else {
                const float sa = (float)a / 255.0f;
                const float inv_sa = 1.0f - sa;
                const float da = (float)dst[3] / 255.0f;
                const float oa = sa + da * inv_sa;
                if (oa > 0.0f) {
                    const float inv_oa = 1.0f / oa;
                    dst[0] = (uint8_t)((r * sa + dst[0] * da * inv_sa) * inv_oa + 0.5f);
                    dst[1] = (uint8_t)((g * sa + dst[1] * da * inv_sa) * inv_oa + 0.5f);
                    dst[2] = (uint8_t)((b * sa + dst[2] * da * inv_sa) * inv_oa + 0.5f);
                    dst[3] = (uint8_t)(oa * 255.0f + 0.5f);
                }
            }
        }
    }
}

inline void write_px(uint8_t* dst, uint8_t r, uint8_t g, uint8_t b, uint8_t a, bool blend) {
    if (!blend) {
        dst[0] = r; dst[1] = g; dst[2] = b; dst[3] = 255;
    } else {
        const float sa = (float)a / 255.0f;
        const float inv_sa = 1.0f - sa;
        const float da = (float)dst[3] / 255.0f;
        const float oa = sa + da * inv_sa;
        if (oa > 0.0f) {
            const float inv_oa = 1.0f / oa;
            dst[0] = (uint8_t)((r * sa + dst[0] * da * inv_sa) * inv_oa + 0.5f);
            dst[1] = (uint8_t)((g * sa + dst[1] * da * inv_sa) * inv_oa + 0.5f);
            dst[2] = (uint8_t)((b * sa + dst[2] * da * inv_sa) * inv_oa + 0.5f);
            dst[3] = (uint8_t)(oa * 255.0f + 0.5f);
        }
    }
}

} // namespace

void voxel_camera_basis(float yaw, float pitch,
                        float right[3], float up[3], float dir[3]) {
    const float cy = cosf(yaw);
    const float sy = sinf(yaw);
    const float cp = cosf(pitch);
    const float sp = sinf(pitch);
    dir[0]   =  cp * sy;
    dir[1]   = -cp * cy;
    dir[2]   =  sp;
    right[0] =  cy;
    right[1] =  sy;
    right[2] =  0.0f;
    up[0]    = -sp * sy;
    up[1]    =  sp * cy;
    up[2]    =  cp;
}

static bool scene_is_upright(const VoxelScene& scene) {
    if (scene.source_plane == "front" || scene.main_face == "front") return true;
    if (!scene.is_25d && scene.bounds_valid) {
        const int32_t span_y = scene.max_y - scene.min_y;
        const int32_t span_z = scene.max_z - scene.min_z;
        if (span_z > (int32_t)((float)std::max(1, span_y) * 1.4f)) return true;
    }
    return false;
}

void voxel_camera_fit(const VoxelScene& scene, VoxelCamera& cam, bool reset_angles) {
    float bmin[3], bmax[3];
    scene_bounds_f(scene, bmin, bmax);
    cam.target[0] = (bmin[0] + bmax[0]) * 0.5f;
    cam.target[1] = (bmin[1] + bmax[1]) * 0.5f;
    cam.target[2] = (bmin[2] + bmax[2]) * 0.5f;

    const float ex = bmax[0] - bmin[0];
    const float ey = bmax[1] - bmin[1];
    const float ez = bmax[2] - bmin[2];
    const float radius = std::max(1.0f, 0.5f * sqrtf(ex * ex + ey * ey + ez * ez));
    const float half_fov = std::max(10.0f, cam.fov_deg) * 0.5f * kDegToRad;
    cam.distance = (radius / sinf(half_fov)) * 1.12f;

    if (reset_angles) {
        default_iso_angles(scene, cam.yaw, cam.pitch);
        cam.perspective_weight = scene.is_25d ? 0.35f : 1.0f;
    }
}

void voxel_camera_apply_mode(const VoxelScene& scene, ViewMode mode,
                             VoxelCamera& cam, bool reset_fit) {
    const bool upright = scene_is_upright(scene);
    if (reset_fit)
        voxel_camera_fit(scene, cam, false);

    switch (mode) {
    case ViewMode::Mode2D:
        cam.perspective_weight = 0.0f;
        cam.unlit = true;
        cam.show_grid = false;
        cam.yaw = 0.0f;
        cam.pitch = upright ? 0.0f : (0.5f * kPi);
        break;
    case ViewMode::Mode25D:
        cam.perspective_weight = 0.35f;
        cam.unlit = false;
        cam.show_grid = true;
        if (upright) {
            cam.yaw = 20.0f * kDegToRad;
            cam.pitch = 20.0f * kDegToRad;
        } else {
            cam.yaw = 28.0f * kDegToRad;
            cam.pitch = 32.0f * kDegToRad;
        }
        break;
    case ViewMode::Mode3D:
        cam.perspective_weight = 1.0f;
        cam.unlit = false;
        cam.show_grid = true;
        if (upright) {
            cam.yaw = 20.0f * kDegToRad;
            cam.pitch = 16.0f * kDegToRad;
        } else {
            cam.yaw = 26.0f * kDegToRad;
            cam.pitch = 26.0f * kDegToRad;
        }
        break;
    }
}

void voxel_camera_set_preset(const VoxelScene& scene, VoxelCamera& cam,
                             VoxelViewPreset preset) {
    float bmin[3], bmax[3];
    scene_bounds_f(scene, bmin, bmax);
    cam.target[0] = (bmin[0] + bmax[0]) * 0.5f;
    cam.target[1] = (bmin[1] + bmax[1]) * 0.5f;
    cam.target[2] = (bmin[2] + bmax[2]) * 0.5f;

    switch (preset) {
    case VoxelViewPreset::Iso:
        default_iso_angles(scene, cam.yaw, cam.pitch);
        break;
    case VoxelViewPreset::Front:
        cam.yaw = 0.0f;
        cam.pitch = 0.0f;
        break;
    case VoxelViewPreset::Back:
        cam.yaw = kPi;
        cam.pitch = 0.0f;
        break;
    case VoxelViewPreset::Left:
        cam.yaw = -0.5f * kPi;
        cam.pitch = 0.0f;
        break;
    case VoxelViewPreset::Right:
        cam.yaw = 0.5f * kPi;
        cam.pitch = 0.0f;
        break;
    case VoxelViewPreset::Top:
        cam.yaw = 0.0f;
        cam.pitch = 0.5f * kPi;
        break;
    case VoxelViewPreset::Bottom:
        cam.yaw = 0.0f;
        cam.pitch = -0.5f * kPi;
        break;
    }
}

void voxel_camera_mvp(const VoxelCamera& cam, float aspect,
                      float near_z, float far_z, float out_mvp[16]) {
    const float a = std::max(0.01f, aspect);
    float right[3], up[3], dir[3];
    voxel_camera_basis(cam.yaw, cam.pitch, right, up, dir);

    const float eye[3] = {
        cam.target[0] + dir[0] * cam.distance,
        cam.target[1] + dir[1] * cam.distance,
        cam.target[2] + dir[2] * cam.distance,
    };

    // Column-major OpenGL view matrix (eye looks along -dir).
    float view[16] = {
        right[0], up[0], dir[0], 0.0f,
        right[1], up[1], dir[1], 0.0f,
        right[2], up[2], dir[2], 0.0f,
        -(right[0] * eye[0] + right[1] * eye[1] + right[2] * eye[2]),
        -(up[0] * eye[0] + up[1] * eye[1] + up[2] * eye[2]),
        -(dir[0] * eye[0] + dir[1] * eye[1] + dir[2] * eye[2]),
        1.0f,
    };

    const float half_fov = std::max(10.0f, cam.fov_deg) * 0.5f * kDegToRad;
    const float half_h = std::max(0.5f, cam.distance * tanf(half_fov));
    const float d0 = std::max(0.1f, cam.distance);
    const float t = std::clamp(cam.perspective_weight, 0.0f, 1.0f);
    float proj[16] = {0};

    // Unified OpenGL [-1, +1] NDC blend projection matching pixel-world-core:
    // t=0 -> pure ortho, t=0.35 -> 2.5D semi-ortho, t=1 -> full perspective.
    float n, f;
    if (t < 1e-4f) {
        const float ortho_span = std::max(10.0f, far_z);
        n = cam.distance - ortho_span;
        f = cam.distance + ortho_span;
    } else {
        n = std::max(0.1f, near_z);
        f = std::max(n + 1.0f, far_z);
    }
    const float wn = t * n + (1.0f - t) * d0;
    const float wf = t * f + (1.0f - t) * d0;
    const float inv_fn = 1.0f / (f - n);
    proj[0]  = d0 / (half_h * a);
    proj[5]  = d0 / half_h;
    proj[10] = -(wf + wn) * inv_fn;
    proj[11] = -t;
    proj[14] = -(wf * n + wn * f) * inv_fn;
    proj[15] = (1.0f - t) * d0;
    mul_mat4(proj, view, out_mvp);
}

bool build_voxel_scene_from_rgba(const RgbaImage& img, bool ground_plane,
                                 int max_edge, VoxelScene& out) {
    out = VoxelScene{};
    if (img.empty() || img.pixels.empty() || img.pixels.size() < img.byte_size())
        return false;

    const int limit = std::max(1, max_edge);
    int w = img.width;
    int h = img.height;
    if (w > limit || h > limit) {
        const float s = (float)limit / (float)std::max(w, h);
        w = std::max(1, (int)lroundf((float)w * s));
        h = std::max(1, (int)lroundf((float)h * s));
    }

    out.is_25d = false;
    out.width = w;
    out.height = h;
    out.depth = 1;
    out.source_plane = ground_plane ? "ground" : "front";
    out.main_face = ground_plane ? "top" : "front";

    VoxelLayerData ly;
    ly.name = "layer_0";
    ly.visible = true;
    ly.opacity = 1.0f;
    ly.voxels.reserve((size_t)w * (size_t)h / 2u);

    bool first = true;
    for (int py = 0; py < h; ++py) {
        const int sy = (h == img.height) ? py : (int)((int64_t)py * img.height / h);
        for (int px = 0; px < w; ++px) {
            const int sx = (w == img.width) ? px : (int)((int64_t)px * img.width / w);
            const uint8_t* p = img.pixels.data() + ((size_t)sy * (size_t)img.width + (size_t)sx) * 4u;
            if (p[3] == 0) continue;
            const uint32_t rgba = (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                                  ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
            const int32_t vx = px;
            const int32_t vy = ground_plane ? (h - 1 - py) : 0;
            const int32_t vz = ground_plane ? 0 : (h - 1 - py);
            ly.voxels.push_back({vx, vy, vz, rgba});
            if (first) {
                out.min_x = out.max_x = vx;
                out.min_y = out.max_y = vy;
                out.min_z = out.max_z = vz;
                first = false;
            } else {
                out.min_x = std::min(out.min_x, vx);
                out.min_y = std::min(out.min_y, vy);
                out.min_z = std::min(out.min_z, vz);
                out.max_x = std::max(out.max_x, vx);
                out.max_y = std::max(out.max_y, vy);
                out.max_z = std::max(out.max_z, vz);
            }
        }
    }

    out.bounds_valid = !first;
    out.total_voxels = ly.voxels.size();
    VoxelFrameData fd;
    fd.duration_ms = -1;
    fd.layers.push_back(std::move(ly));
    out.frames.push_back(std::move(fd));
    return true;
}

void voxel_light_dir(const VoxelCamera& cam, float out_dir[3]) {
    float right[3], up[3], dir[3];
    voxel_camera_basis(cam.yaw, cam.pitch, right, up, dir);
    out_dir[0] = right[0] * 0.35f + up[0] * 0.65f + dir[0] * 0.68f;
    out_dir[1] = right[1] * 0.35f + up[1] * 0.65f + dir[1] * 0.68f;
    out_dir[2] = right[2] * 0.35f + up[2] * 0.65f + dir[2] * 0.68f;
    norm3(out_dir);
}

float voxel_face_shade(int face_idx, const float light_dir[3]) {
    if (face_idx < 0 || face_idx >= 6) return 1.0f;
    const float ndl = std::max(0.0f,
        kFaceDx[face_idx] * light_dir[0] +
        kFaceDy[face_idx] * light_dir[1] +
        kFaceDz[face_idx] * light_dir[2]);
    return kFaceStep[face_idx] * (0.86f + 0.14f * ndl);
}

struct FaceCell {
    int32_t s = 0;
    int32_t u = 0;
    int32_t v = 0;
    uint32_t rgba = 0;
};

inline void emit_greedy_quad(std::vector<VoxelVertex>& verts, int face_idx,
                             int32_t s, int32_t u0, int32_t u1,
                             int32_t v0, int32_t v1, uint32_t rgba) {
    const uint8_t r = (uint8_t)(rgba & 0xFFu);
    const uint8_t g = (uint8_t)((rgba >> 8) & 0xFFu);
    const uint8_t b = (uint8_t)((rgba >> 16) & 0xFFu);
    const uint8_t a = (uint8_t)((rgba >> 24) & 0xFFu);
    const float fs = (float)s;
    const float fs1 = (float)(s + 1);
    const float fu0 = (float)u0, fu1 = (float)u1;
    const float fv0 = (float)v0, fv1 = (float)v1;
    switch (face_idx) {
    case 0: // +X: s=x, u=y, v=z
        verts.push_back({fs1, fu0, fv0, r, g, b, a});
        verts.push_back({fs1, fu1, fv0, r, g, b, a});
        verts.push_back({fs1, fu1, fv1, r, g, b, a});
        verts.push_back({fs1, fu0, fv1, r, g, b, a});
        break;
    case 1: // -X: s=x, u=y, v=z
        verts.push_back({fs, fu1, fv0, r, g, b, a});
        verts.push_back({fs, fu0, fv0, r, g, b, a});
        verts.push_back({fs, fu0, fv1, r, g, b, a});
        verts.push_back({fs, fu1, fv1, r, g, b, a});
        break;
    case 2: // +Y: s=y, u=x, v=z
        verts.push_back({fu1, fs1, fv0, r, g, b, a});
        verts.push_back({fu0, fs1, fv0, r, g, b, a});
        verts.push_back({fu0, fs1, fv1, r, g, b, a});
        verts.push_back({fu1, fs1, fv1, r, g, b, a});
        break;
    case 3: // -Y: s=y, u=x, v=z
        verts.push_back({fu0, fs, fv0, r, g, b, a});
        verts.push_back({fu1, fs, fv0, r, g, b, a});
        verts.push_back({fu1, fs, fv1, r, g, b, a});
        verts.push_back({fu0, fs, fv1, r, g, b, a});
        break;
    case 4: // +Z: s=z, u=x, v=y
        verts.push_back({fu0, fv0, fs1, r, g, b, a});
        verts.push_back({fu1, fv0, fs1, r, g, b, a});
        verts.push_back({fu1, fv1, fs1, r, g, b, a});
        verts.push_back({fu0, fv1, fs1, r, g, b, a});
        break;
    case 5: // -Z: s=z, u=x, v=y
        verts.push_back({fu0, fv1, fs, r, g, b, a});
        verts.push_back({fu1, fv1, fs, r, g, b, a});
        verts.push_back({fu1, fv0, fs, r, g, b, a});
        verts.push_back({fu0, fv0, fs, r, g, b, a});
        break;
    }
}

void greedy_merge_face(int face_idx, const std::vector<FaceCell>& cells,
                       int32_t s_min, int32_t s_max,
                       int32_t u_min, int32_t u_max,
                       int32_t v_min, int32_t v_max,
                       std::vector<uint32_t>& plane,
                       std::vector<VoxelVertex>& out_verts) {
    if (cells.empty()) return;
    const size_t s_span = (size_t)((int64_t)s_max - (int64_t)s_min + 1);
    const int32_t u_span = (int32_t)((int64_t)u_max - (int64_t)u_min + 1);
    const int32_t v_span = (int32_t)((int64_t)v_max - (int64_t)v_min + 1);
    if (s_span == 0 || u_span <= 0 || v_span <= 0) return;

    // O(N) counting sort by slice index.
    std::vector<uint32_t> counts(s_span, 0u);
    for (const auto& c : cells)
        counts[(size_t)(c.s - s_min)]++;
    std::vector<uint32_t> offsets(s_span + 1, 0u);
    for (size_t i = 0; i < s_span; ++i)
        offsets[i + 1] = offsets[i] + counts[i];

    std::vector<uint32_t> cursor = offsets;
    std::vector<FaceCell> sorted(cells.size());
    for (const auto& c : cells)
        sorted[cursor[(size_t)(c.s - s_min)]++] = c;

    const size_t plane_sz = (size_t)u_span * (size_t)v_span;
    if (plane.size() < plane_sz) plane.assign(plane_sz, 0u);

    for (size_t si = 0; si < s_span; ++si) {
        const uint32_t beg = offsets[si];
        const uint32_t end = offsets[si + 1];
        if (beg == end) continue;

        int32_t lo_u = u_span, hi_u = -1;
        int32_t lo_v = v_span, hi_v = -1;
        for (uint32_t k = beg; k < end; ++k) {
            const int32_t lu = sorted[k].u - u_min;
            const int32_t lv = sorted[k].v - v_min;
            plane[(size_t)lv * (size_t)u_span + (size_t)lu] = sorted[k].rgba;
            if (lu < lo_u) lo_u = lu;
            if (lu > hi_u) hi_u = lu;
            if (lv < lo_v) lo_v = lv;
            if (lv > hi_v) hi_v = lv;
        }

        const int32_t s = s_min + (int32_t)si;
        for (int32_t lv = lo_v; lv <= hi_v; ++lv) {
            uint32_t* row = plane.data() + (size_t)lv * (size_t)u_span;
            for (int32_t lu = lo_u; lu <= hi_u; ) {
                const uint32_t col = row[lu];
                if (col == 0u) { ++lu; continue; }

                int32_t w = 1;
                while (lu + w <= hi_u && row[lu + w] == col) ++w;

                int32_t h = 1;
                while (lv + h <= hi_v) {
                    const uint32_t* nrow = plane.data() + (size_t)(lv + h) * (size_t)u_span + lu;
                    bool ok = true;
                    for (int32_t x = 0; x < w; ++x) {
                        if (nrow[x] != col) { ok = false; break; }
                    }
                    if (!ok) break;
                    ++h;
                }

                // Clear merged rectangle so `plane` stays clean without full memset.
                for (int32_t dy = 0; dy < h; ++dy) {
                    uint32_t* crow = plane.data() + (size_t)(lv + dy) * (size_t)u_span + lu;
                    memset(crow, 0, (size_t)w * sizeof(uint32_t));
                }

                emit_greedy_quad(out_verts, face_idx, s,
                                 u_min + lu, u_min + lu + w,
                                 v_min + lv, v_min + lv + h, col);
                lu += w;
            }
        }
    }
}

bool build_voxel_mesh(const VoxelScene& scene, int frame_idx,
                      const std::vector<bool>* layer_vis, VoxelMesh& out) {
    out = VoxelMesh{};
    if (frame_idx < 0 || frame_idx >= (int)scene.frames.size()) return false;

    ResolvedVoxels res;
    resolve_frame_voxels(scene, frame_idx, layer_vis, res);
    out.visible_voxel_count = res.total_visible;
    if (!res.has_bounds) {
        scene_bounds_f(scene, out.bounds_min, out.bounds_max);
        out.has_bounds = false;
        return true;
    }

    out.bounds_min[0] = (float)res.min_x;
    out.bounds_min[1] = (float)res.min_y;
    out.bounds_min[2] = (float)res.min_z;
    out.bounds_max[0] = (float)res.max_x + 1.0f;
    out.bounds_max[1] = (float)res.max_y + 1.0f;
    out.bounds_max[2] = (float)res.max_z + 1.0f;
    out.has_bounds = true;

    FaceBucket opaque_buckets[6];
    FaceBucket trans_buckets[6];

    const int64_t dx = (int64_t)res.max_x - (int64_t)res.min_x + 1;
    const int64_t dy = (int64_t)res.max_y - (int64_t)res.min_y + 1;
    const int64_t dz = (int64_t)res.max_z - (int64_t)res.min_z + 1;
    constexpr int64_t kMaxSliceSpan = 16384;
    constexpr uint64_t kMaxPlaneCells = 4000000ULL;
    const bool can_greedy =
        res.opaque_occ.use_dense &&
        dx > 0 && dy > 0 && dz > 0 &&
        dx <= kMaxSliceSpan && dy <= kMaxSliceSpan && dz <= kMaxSliceSpan &&
        (uint64_t)dy * (uint64_t)dz <= kMaxPlaneCells &&
        (uint64_t)dx * (uint64_t)dz <= kMaxPlaneCells &&
        (uint64_t)dx * (uint64_t)dy <= kMaxPlaneCells;

    if (can_greedy) {
        std::vector<FaceCell> face_cells[6];
        const size_t est = res.opaque.size() / 2u + 16u;
        for (int f = 0; f < 6; ++f) face_cells[f].reserve(est);

        for (const auto& v : res.opaque) {
            if (!res.opaque_occ.has(v.x + 1, v.y, v.z))
                face_cells[0].push_back({v.x, v.y, v.z, v.rgba}); // s=x, u=y, v=z
            if (!res.opaque_occ.has(v.x - 1, v.y, v.z))
                face_cells[1].push_back({v.x, v.y, v.z, v.rgba}); // s=x, u=y, v=z
            if (!res.opaque_occ.has(v.x, v.y + 1, v.z))
                face_cells[2].push_back({v.y, v.x, v.z, v.rgba}); // s=y, u=x, v=z
            if (!res.opaque_occ.has(v.x, v.y - 1, v.z))
                face_cells[3].push_back({v.y, v.x, v.z, v.rgba}); // s=y, u=x, v=z
            if (!res.opaque_occ.has(v.x, v.y, v.z + 1))
                face_cells[4].push_back({v.z, v.x, v.y, v.rgba}); // s=z, u=x, v=y
            if (!res.opaque_occ.has(v.x, v.y, v.z - 1))
                face_cells[5].push_back({v.z, v.x, v.y, v.rgba}); // s=z, u=x, v=y
        }

        std::vector<uint32_t> plane;
        greedy_merge_face(0, face_cells[0], res.min_x, res.max_x, res.min_y, res.max_y, res.min_z, res.max_z, plane, opaque_buckets[0].verts);
        greedy_merge_face(1, face_cells[1], res.min_x, res.max_x, res.min_y, res.max_y, res.min_z, res.max_z, plane, opaque_buckets[1].verts);
        greedy_merge_face(2, face_cells[2], res.min_y, res.max_y, res.min_x, res.max_x, res.min_z, res.max_z, plane, opaque_buckets[2].verts);
        greedy_merge_face(3, face_cells[3], res.min_y, res.max_y, res.min_x, res.max_x, res.min_z, res.max_z, plane, opaque_buckets[3].verts);
        greedy_merge_face(4, face_cells[4], res.min_z, res.max_z, res.min_x, res.max_x, res.min_y, res.max_y, plane, opaque_buckets[4].verts);
        greedy_merge_face(5, face_cells[5], res.min_z, res.max_z, res.min_x, res.max_x, res.min_y, res.max_y, plane, opaque_buckets[5].verts);
    } else {
        if (res.multi_layer && res.opaque.size() > 1) {
            std::sort(res.opaque.begin(), res.opaque.end(),
                      [](const Voxel& a, const Voxel& b) {
                          if (a.x != b.x) return a.x < b.x;
                          if (a.y != b.y) return a.y < b.y;
                          return a.z < b.z;
                      });
        }
        for (const auto& v : res.opaque) {
            for (int f = 0; f < 6; ++f) {
                if (res.opaque_occ.has(v.x + kFaceDx[f], v.y + kFaceDy[f], v.z + kFaceDz[f]))
                    continue;
                emit_quad(opaque_buckets[f], f, v.x, v.y, v.z, v.rgba, f < 4);
            }
        }
    }

    for (const auto& v : res.trans) {
        for (int f = 0; f < 6; ++f) {
            if (res.opaque_occ.has(v.x + kFaceDx[f], v.y + kFaceDy[f], v.z + kFaceDz[f]))
                continue;
            emit_quad(trans_buckets[f], f, v.x, v.y, v.z, v.rgba, false);
        }
    }

    size_t total_verts = 0;
    for (int f = 0; f < 6; ++f)
        total_verts += opaque_buckets[f].verts.size() + trans_buckets[f].verts.size();
    out.vertices.reserve(total_verts);

    for (int f = 0; f < 6; ++f) {
        out.opaque_faces[f].first_quad = (uint32_t)(out.vertices.size() / 4);
        out.opaque_faces[f].quad_count = (uint32_t)(opaque_buckets[f].verts.size() / 4);
        out.vertices.insert(out.vertices.end(),
                            opaque_buckets[f].verts.begin(), opaque_buckets[f].verts.end());
    }
    for (int f = 0; f < 6; ++f) {
        out.trans_faces[f].first_quad = (uint32_t)(out.vertices.size() / 4);
        out.trans_faces[f].quad_count = (uint32_t)(trans_buckets[f].verts.size() / 4);
        out.vertices.insert(out.vertices.end(),
                            trans_buckets[f].verts.begin(), trans_buckets[f].verts.end());
    }
    return true;
}

bool render_voxel_cpu(const VoxelScene& scene, int frame_idx,
                      const std::vector<bool>* layer_vis,
                      int out_w, int out_h,
                      const VoxelCamera* cam_opt, RgbaImage& out) {
    if (out_w <= 0 || out_h <= 0 ||
        frame_idx < 0 || frame_idx >= (int)scene.frames.size())
        return false;

    out.width = out_w;
    out.height = out_h;
    out.pixels.assign((size_t)out_w * (size_t)out_h * 4u, 0);

    ResolvedVoxels res;
    resolve_frame_voxels(scene, frame_idx, layer_vis, res);
    if (!res.has_bounds) return true;

    VoxelCamera cam;
    if (cam_opt) {
        cam = *cam_opt;
    } else {
        voxel_camera_fit(scene, cam, true);
    }

    float right[3], up[3], dir[3];
    voxel_camera_basis(cam.yaw, cam.pitch, right, up, dir);

    float light[3];
    voxel_light_dir(cam, light);
    float face_sh[6];
    for (int f = 0; f < 6; ++f)
        face_sh[f] = cam.unlit ? 1.0f : voxel_face_shade(f, light);

    float target[3] = { cam.target[0], cam.target[1], cam.target[2] };
    float scale = 1.0f;
    if (!cam_opt) {
        const float bmin[3] = { (float)res.min_x, (float)res.min_y, (float)res.min_z };
        const float bmax[3] = { (float)res.max_x + 1.0f, (float)res.max_y + 1.0f, (float)res.max_z + 1.0f };
        float umin = 1e30f, umax = -1e30f, vmin = 1e30f, vmax = -1e30f;
        for (int mask = 0; mask < 8; ++mask) {
            const float cx = (mask & 1) ? bmax[0] : bmin[0];
            const float cy = (mask & 2) ? bmax[1] : bmin[1];
            const float cz = (mask & 4) ? bmax[2] : bmin[2];
            const float u = cx * right[0] + cy * right[1] + cz * right[2];
            const float v = cx * up[0] + cy * up[1] + cz * up[2];
            umin = std::min(umin, u); umax = std::max(umax, u);
            vmin = std::min(vmin, v); vmax = std::max(vmax, v);
        }
        const float span_u = std::max(1.0f, umax - umin);
        const float span_v = std::max(1.0f, vmax - vmin);
        const float pad_w = (float)out_w * 0.90f;
        const float pad_h = (float)out_h * 0.90f;
        scale = std::min(pad_w / span_u, pad_h / span_v);
        const float mid_u = (umin + umax) * 0.5f;
        const float mid_v = (vmin + vmax) * 0.5f;
        target[0] = right[0] * mid_u + up[0] * mid_v;
        target[1] = right[1] * mid_u + up[1] * mid_v;
        target[2] = right[2] * mid_u + up[2] * mid_v;
    } else {
        const float half_fov = std::max(10.0f, cam.fov_deg) * 0.5f * kDegToRad;
        const float hh = std::max(0.5f, cam.distance * tanf(half_fov));
        scale = ((float)out_h * 0.5f) / hh;
    }

    const float cx_scr = (float)out_w * 0.5f;
    const float cy_scr = (float)out_h * 0.5f;
    std::vector<float> zbuf((size_t)out_w * (size_t)out_h, -1e30f);

    // Camera-facing axis signs (3 visible faces of any axis-aligned voxel cube).
    const int vis_faces[3] = {
        (dir[0] >= 0.0f) ? 0 : 1,
        (dir[1] >= 0.0f) ? 2 : 3,
        (dir[2] >= 0.0f) ? 4 : 5,
    };
    const float abs_dir[3] = { fabsf(dir[0]), fabsf(dir[1]), fabsf(dir[2]) };

    auto project = [&](float wx, float wy, float wz, float p[3]) {
        const float rx = wx - target[0];
        const float ry = wy - target[1];
        const float rz = wz - target[2];
        p[0] = cx_scr + (rx * right[0] + ry * right[1] + rz * right[2]) * scale;
        p[1] = cy_scr - (rx * up[0] + ry * up[1] + rz * up[2]) * scale;
        p[2] = rx * dir[0] + ry * dir[1] + rz * dir[2];
    };

    auto shade_color = [&](uint32_t rgba, int face, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) {
        const float sh = face_sh[face];
        r = (uint8_t)std::clamp((int)((rgba & 0xFFu) * sh + 0.5f), 0, 255);
        g = (uint8_t)std::clamp((int)(((rgba >> 8) & 0xFFu) * sh + 0.5f), 0, 255);
        b = (uint8_t)std::clamp((int)(((rgba >> 16) & 0xFFu) * sh + 0.5f), 0, 255);
        a = (uint8_t)((rgba >> 24) & 0xFFu);
    };

    const bool use_tris = (scale > 1.35f);
    const int splat = (scale <= 0.85f) ? 1 : 2;

    auto draw_list = [&](const std::vector<Voxel>& list, bool blend) {
        for (const auto& v : list) {
            if (!use_tris) {
                int best_face = -1;
                float best_w = -1.0f;
                for (int k = 0; k < 3; ++k) {
                    const int f = vis_faces[k];
                    if (res.opaque_occ.has(v.x + kFaceDx[f], v.y + kFaceDy[f], v.z + kFaceDz[f]))
                        continue;
                    if (abs_dir[k] > best_w) {
                        best_w = abs_dir[k];
                        best_face = f;
                    }
                }
                if (best_face < 0) continue;
                float p[3];
                project((float)v.x + 0.5f, (float)v.y + 0.5f, (float)v.z + 0.5f, p);
                uint8_t r, g, b, a;
                shade_color(v.rgba, best_face, r, g, b, a);
                const int px0 = (splat == 1) ? (int)floorf(p[0]) : (int)floorf(p[0] - 0.5f);
                const int py0 = (splat == 1) ? (int)floorf(p[1]) : (int)floorf(p[1] - 0.5f);
                for (int dy = 0; dy < splat; ++dy) {
                    const int py = py0 + dy;
                    if (py < 0 || py >= out_h) continue;
                    for (int dx = 0; dx < splat; ++dx) {
                        const int px = px0 + dx;
                        if (px < 0 || px >= out_w) continue;
                        const size_t idx = (size_t)py * (size_t)out_w + (size_t)px;
                        if (p[2] <= zbuf[idx]) continue;
                        if (!blend) zbuf[idx] = p[2];
                        write_px(out.pixels.data() + idx * 4u, r, g, b, a, blend);
                    }
                }
            } else {
                for (int k = 0; k < 3; ++k) {
                    if (abs_dir[k] < 1e-5f) continue;
                    const int f = vis_faces[k];
                    if (res.opaque_occ.has(v.x + kFaceDx[f], v.y + kFaceDy[f], v.z + kFaceDz[f]))
                        continue;
                    float q[4][3];
                    for (int c = 0; c < 4; ++c) {
                        project((float)v.x + kQuadVerts[f][c][0],
                                (float)v.y + kQuadVerts[f][c][1],
                                (float)v.z + kQuadVerts[f][c][2], q[c]);
                    }
                    uint8_t r, g, b, a;
                    shade_color(v.rgba, f, r, g, b, a);
                    raster_tri(out.pixels.data(), zbuf.data(), out_w, out_h, q[0], q[1], q[2], r, g, b, a, blend);
                    raster_tri(out.pixels.data(), zbuf.data(), out_w, out_h, q[0], q[2], q[3], r, g, b, a, blend);
                }
            }
        }
    };

    draw_list(res.opaque, false);

    if (!res.trans.empty()) {
        std::sort(res.trans.begin(), res.trans.end(),
                  [&](const Voxel& a, const Voxel& b) {
                      const float da = a.x * dir[0] + a.y * dir[1] + a.z * dir[2];
                      const float db = b.x * dir[0] + b.y * dir[1] + b.z * dir[2];
                      return da < db; // back-to-front
                  });
        draw_list(res.trans, true);
    }
    return true;
}

} // namespace pxb
