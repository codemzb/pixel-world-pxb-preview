// voxel_gl.cpp - OpenGL 2.1 core voxel renderer (GLSL 1.20) with LRU VBO cache,
// conservative 6-direction bucket culling, and optional FBO static-frame cache.
#include "voxel_gl.h"
#include "gl_loader.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace pxb {
namespace {

// 16000 quads * 4 verts = 64000 verts (safely below 0xFFFF primitive restart).
constexpr uint32_t kMaxQuadsPerDraw = 16000u;

constexpr float kFaceNormals[6][3] = {
    { 1.0f,  0.0f,  0.0f}, // +X
    {-1.0f,  0.0f,  0.0f}, // -X
    { 0.0f,  1.0f,  0.0f}, // +Y
    { 0.0f, -1.0f,  0.0f}, // -Y
    { 0.0f,  0.0f,  1.0f}, // +Z
    { 0.0f,  0.0f, -1.0f}, // -Z
};

const char* kVertSrc =
    "#version 120\n"
    "attribute vec3 aPos;\n"
    "attribute vec4 aColor;\n"
    "uniform mat4 uMvp;\n"
    "varying vec4 vColor;\n"
    "void main() {\n"
    "    vColor = aColor;\n"
    "    gl_Position = uMvp * vec4(aPos, 1.0);\n"
    "}\n";

const char* kFragSrc =
    "#version 120\n"
    "uniform vec3 uNormal;\n"
    "uniform vec3 uLightDir;\n"
    "uniform float uUnlit;\n"
    "varying vec4 vColor;\n"
    "void main() {\n"
    "    if (uUnlit > 0.5) {\n"
    "        gl_FragColor = vColor;\n"
    "        return;\n"
    "    }\n"
    "    float faceStep = 0.95;\n"
    "    if (uNormal.z > 0.6) {\n"
    "        faceStep = 1.00;\n"
    "    } else if (uNormal.z < -0.6) {\n"
    "        faceStep = 0.72;\n"
    "    } else if (uNormal.y < -0.6) {\n"
    "        faceStep = 0.95;\n"
    "    } else if (uNormal.y > 0.6) {\n"
    "        faceStep = 0.85;\n"
    "    } else if (uNormal.x > 0.6) {\n"
    "        faceStep = 0.89;\n"
    "    } else {\n"
    "        faceStep = 0.83;\n"
    "    }\n"
    "    float ndl = max(0.0, dot(uNormal, uLightDir));\n"
    "    float shade = faceStep * (0.86 + 0.14 * ndl);\n"
    "    gl_FragColor = vec4(vColor.rgb * shade, vColor.a);\n"
    "}\n";

unsigned int compile_shader(GLenum type, const char* src) {
    unsigned int sh = pfn_glCreateShader(type);
    if (!sh) return 0;
    const GLchar* s = src;
    pfn_glShaderSource(sh, 1, &s, nullptr);
    pfn_glCompileShader(sh);
    GLint ok = 0;
    pfn_glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        pfn_glDeleteShader(sh);
        return 0;
    }
    return sh;
}

float choose_grid_step(float span) {
    static constexpr float kSteps[] = {1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 32.0f, 64.0f, 128.0f};
    for (float st : kSteps) {
        if (span / st <= 28.0f) return st;
    }
    return 256.0f;
}

} // namespace

bool VoxelGlRenderer::FboCacheKey::matches(const FboCacheKey& o) const {
    return yaw == o.yaw && pitch == o.pitch && distance == o.distance &&
           target[0] == o.target[0] && target[1] == o.target[1] && target[2] == o.target[2] &&
           fov_deg == o.fov_deg && persp == o.persp &&
           unlit == o.unlit && show_grid == o.show_grid && dark == o.dark &&
           vp_w == o.vp_w && vp_h == o.vp_h &&
           bg[0] == o.bg[0] && bg[1] == o.bg[1] && bg[2] == o.bg[2] && bg[3] == o.bg[3] &&
           scene_gen == o.scene_gen;
}

bool VoxelGlRenderer::init() {
    if (ready_) return true;
    if (!gl_has_3d_support()) return false;

    unsigned int vs = compile_shader(GL_VERTEX_SHADER, kVertSrc);
    unsigned int fs = compile_shader(GL_FRAGMENT_SHADER, kFragSrc);
    if (!vs || !fs) {
        if (vs) pfn_glDeleteShader(vs);
        if (fs) pfn_glDeleteShader(fs);
        return false;
    }
    prog_ = pfn_glCreateProgram();
    pfn_glAttachShader(prog_, vs);
    pfn_glAttachShader(prog_, fs);
    pfn_glLinkProgram(prog_);
    pfn_glDeleteShader(vs);
    pfn_glDeleteShader(fs);

    GLint ok = 0;
    pfn_glGetProgramiv(prog_, GL_LINK_STATUS, &ok);
    if (!ok) {
        pfn_glDeleteProgram(prog_);
        prog_ = 0;
        return false;
    }

    loc_mvp_       = pfn_glGetUniformLocation(prog_, "uMvp");
    loc_normal_    = pfn_glGetUniformLocation(prog_, "uNormal");
    loc_light_dir_ = pfn_glGetUniformLocation(prog_, "uLightDir");
    loc_unlit_     = pfn_glGetUniformLocation(prog_, "uUnlit");
    loc_pos_       = pfn_glGetAttribLocation(prog_, "aPos");
    loc_color_     = pfn_glGetAttribLocation(prog_, "aColor");
    if (loc_pos_ < 0 || loc_color_ < 0 || loc_mvp_ < 0) {
        pfn_glDeleteProgram(prog_);
        prog_ = 0;
        return false;
    }

    pfn_glGenBuffers(1, &ibo_);
    pfn_glGenBuffers(1, &grid_vbo_);

    // Static quad index buffer for chunked drawing.
    std::vector<uint16_t> idx;
    idx.reserve((size_t)kMaxQuadsPerDraw * 6u);
    for (uint32_t q = 0; q < kMaxQuadsPerDraw; ++q) {
        const uint16_t base = (uint16_t)(q * 4u);
        idx.push_back((uint16_t)(base + 0));
        idx.push_back((uint16_t)(base + 1));
        idx.push_back((uint16_t)(base + 2));
        idx.push_back((uint16_t)(base + 0));
        idx.push_back((uint16_t)(base + 2));
        idx.push_back((uint16_t)(base + 3));
    }
    pfn_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo_);
    pfn_glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                     (GLsizeiptr)(idx.size() * sizeof(uint16_t)),
                     idx.data(), GL_STATIC_DRAW);
    pfn_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

    fbo_supported_ = gl_has_fbo_support();
    ready_ = true;
    return true;
}

void VoxelGlRenderer::destroy_fbo() {
    if (fbo_ && pfn_glDeleteFramebuffers) {
        GLuint f = fbo_;
        pfn_glDeleteFramebuffers(1, &f);
    }
    if (fbo_depth_rbo_ && pfn_glDeleteRenderbuffers) {
        GLuint r = fbo_depth_rbo_;
        pfn_glDeleteRenderbuffers(1, &r);
    }
    if (fbo_color_tex_ && pfn_glDeleteTextures) {
        GLuint t = fbo_color_tex_;
        pfn_glDeleteTextures(1, &t);
    }
    fbo_ = 0;
    fbo_depth_rbo_ = 0;
    fbo_color_tex_ = 0;
    fbo_w_ = 0;
    fbo_h_ = 0;
    fbo_dirty_ = true;
}

void VoxelGlRenderer::shutdown() {
    clear_mesh();
    destroy_fbo();
    if (pfn_glDeleteBuffers) {
        if (ibo_)      { GLuint b = ibo_;      pfn_glDeleteBuffers(1, &b); ibo_ = 0; }
        if (grid_vbo_) { GLuint b = grid_vbo_; pfn_glDeleteBuffers(1, &b); grid_vbo_ = 0; }
    }
    if (pfn_glDeleteProgram && prog_) {
        pfn_glDeleteProgram(prog_);
        prog_ = 0;
    }
    grid_valid_ = false;
    grid_vert_count_ = 0;
    fbo_supported_ = false;
    ready_ = false;
}

void VoxelGlRenderer::clear_mesh() {
    if (pfn_glDeleteBuffers) {
        for (auto& sl : vbo_slots_) {
            if (sl.vbo) {
                GLuint b = sl.vbo;
                pfn_glDeleteBuffers(1, &b);
            }
        }
    }
    vbo_slots_.clear();
    active_slot_ = -1;
    vbo_cache_bytes_ = 0;
    ++scene_gen_;
    grid_valid_ = false;
    fbo_dirty_ = true;
}

bool VoxelGlRenderer::select_cached_mesh(int frame_idx, size_t* out_vis_voxels) {
    if (!ready_) return false;
    for (size_t i = 0; i < vbo_slots_.size(); ++i) {
        if (vbo_slots_[i].frame_idx == frame_idx) {
            vbo_slots_[i].last_use = ++vbo_tick_;
            if (active_slot_ != (int)i) {
                active_slot_ = (int)i;
                ++scene_gen_;
                grid_valid_ = false;
                fbo_dirty_ = true;
            }
            if (out_vis_voxels) *out_vis_voxels = vbo_slots_[i].vis_voxels;
            return true;
        }
    }
    return false;
}

void VoxelGlRenderer::upload_mesh_cached(int frame_idx, const VoxelMesh& mesh) {
    if (!ready_) return;
    const size_t need_bytes = mesh.vertices.size() * sizeof(VoxelVertex);

    int reuse_idx = -1;
    for (size_t i = 0; i < vbo_slots_.size(); ++i) {
        if (vbo_slots_[i].frame_idx == frame_idx) {
            reuse_idx = (int)i;
            break;
        }
    }
    if (reuse_idx >= 0) {
        vbo_cache_bytes_ -= vbo_slots_[reuse_idx].byte_size;
        vbo_slots_[reuse_idx].byte_size = 0;
    }

    // Evict LRU non-target slots until within byte/slot budgets (keep >=1 slot).
    while (!vbo_slots_.empty()) {
        const bool over_slots = (reuse_idx < 0 && vbo_slots_.size() >= kMaxVboSlots);
        const bool over_bytes = (vbo_cache_bytes_ + need_bytes > kMaxVboCacheBytes);
        if (!over_slots && !over_bytes) break;

        int victim = -1;
        for (size_t i = 0; i < vbo_slots_.size(); ++i) {
            if ((int)i == reuse_idx) continue;
            if (victim < 0 || vbo_slots_[i].last_use < vbo_slots_[victim].last_use)
                victim = (int)i;
        }
        if (victim < 0) break;

        if (vbo_slots_[victim].vbo) {
            GLuint b = vbo_slots_[victim].vbo;
            pfn_glDeleteBuffers(1, &b);
        }
        vbo_cache_bytes_ -= vbo_slots_[victim].byte_size;
        vbo_slots_.erase(vbo_slots_.begin() + victim);
        if (reuse_idx > victim) --reuse_idx;
        if (active_slot_ == victim) active_slot_ = -1;
        else if (active_slot_ > victim) --active_slot_;
    }

    if (reuse_idx < 0) {
        VboSlot sl;
        pfn_glGenBuffers(1, &sl.vbo);
        vbo_slots_.push_back(sl);
        reuse_idx = (int)vbo_slots_.size() - 1;
    }

    VboSlot& sl = vbo_slots_[reuse_idx];
    sl.frame_idx = frame_idx;
    sl.byte_size = need_bytes;
    sl.vis_voxels = mesh.visible_voxel_count;
    sl.has_trans = false;
    for (int f = 0; f < 6; ++f) {
        sl.opaque_faces[f] = mesh.opaque_faces[f];
        sl.trans_faces[f] = mesh.trans_faces[f];
        if (sl.trans_faces[f].quad_count > 0) sl.has_trans = true;
    }
    for (int i = 0; i < 3; ++i) {
        sl.bounds_min[i] = mesh.bounds_min[i];
        sl.bounds_max[i] = mesh.bounds_max[i];
    }
    const float ex = sl.bounds_max[0] - sl.bounds_min[0];
    const float ey = sl.bounds_max[1] - sl.bounds_min[1];
    const float ez = sl.bounds_max[2] - sl.bounds_min[2];
    sl.model_radius = std::max(1.0f, 0.5f * sqrtf(ex * ex + ey * ey + ez * ez));
    sl.last_use = ++vbo_tick_;

    pfn_glBindBuffer(GL_ARRAY_BUFFER, sl.vbo);
    if (!mesh.vertices.empty()) {
        pfn_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)need_bytes,
                         mesh.vertices.data(), GL_STATIC_DRAW);
    } else {
        pfn_glBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_STATIC_DRAW);
    }
    pfn_glBindBuffer(GL_ARRAY_BUFFER, 0);

    vbo_cache_bytes_ += need_bytes;
    active_slot_ = reuse_idx;
    ++scene_gen_;
    grid_valid_ = false;
    fbo_dirty_ = true;
}

void VoxelGlRenderer::rebuild_grid(const VboSlot& slot, bool dark_theme) {
    std::vector<VoxelVertex> verts;
    const float z = floorf(slot.bounds_min[2]) - 0.02f;
    const float ex = std::max(4.0f, slot.bounds_max[0] - slot.bounds_min[0]);
    const float ey = std::max(4.0f, slot.bounds_max[1] - slot.bounds_min[1]);
    const float span = std::max(ex, ey);
    const float step = choose_grid_step(span);

    const float pad = step;
    const float x0 = floorf((slot.bounds_min[0] - pad) / step) * step;
    const float x1 = ceilf((slot.bounds_max[0] + pad) / step) * step;
    const float y0 = floorf((slot.bounds_min[1] - pad) / step) * step;
    const float y1 = ceilf((slot.bounds_max[1] + pad) / step) * step;

    const uint8_t gr = dark_theme ? 120 : 120;
    const uint8_t gg = dark_theme ? 130 : 128;
    const uint8_t gb = dark_theme ? 150 : 145;
    const uint8_t ga = dark_theme ? 68  : 78;

    for (float x = x0; x <= x1 + 0.001f; x += step) {
        verts.push_back({x, y0, z, gr, gg, gb, ga});
        verts.push_back({x, y1, z, gr, gg, gb, ga});
    }
    for (float y = y0; y <= y1 + 0.001f; y += step) {
        verts.push_back({x0, y, z, gr, gg, gb, ga});
        verts.push_back({x1, y, z, gr, gg, gb, ga});
    }

    const float ax = x0, ay = y0, az = z + 0.03f;
    const float axis_len = std::max(4.0f, span * 0.16f);
    verts.push_back({ax, ay, az, 235, 86, 86, 220});
    verts.push_back({ax + axis_len, ay, az, 235, 86, 86, 220});
    verts.push_back({ax, ay, az, 72, 200, 118, 220});
    verts.push_back({ax, ay + axis_len, az, 72, 200, 118, 220});
    verts.push_back({ax, ay, az, 86, 146, 245, 220});
    verts.push_back({ax, ay, az + axis_len, 86, 146, 245, 220});

    grid_vert_count_ = (int)verts.size();
    pfn_glBindBuffer(GL_ARRAY_BUFFER, grid_vbo_);
    pfn_glBufferData(GL_ARRAY_BUFFER,
                     (GLsizeiptr)(verts.size() * sizeof(VoxelVertex)),
                     verts.data(), GL_STATIC_DRAW);
    pfn_glBindBuffer(GL_ARRAY_BUFFER, 0);
    grid_dark_ = dark_theme;
    grid_scene_gen_ = scene_gen_;
    grid_valid_ = true;
}

void VoxelGlRenderer::draw_scene_internal(const VoxelCamera& cam, int vp_w, int vp_h,
                                          bool dark_theme) {
    if (active_slot_ < 0 || active_slot_ >= (int)vbo_slots_.size()) return;
    const VboSlot& slot = vbo_slots_[active_slot_];

    const float aspect = (float)vp_w / (float)vp_h;
    const float near_z = std::max(0.1f, cam.distance - slot.model_radius * 3.0f);
    const float far_z = std::max(near_z + 10.0f, cam.distance + slot.model_radius * 4.0f);
    float mvp[16];
    voxel_camera_mvp(cam, aspect, near_z, far_z, mvp);
    float ldir[3];
    voxel_light_dir(cam, ldir);

    float right[3], up[3], dir[3];
    voxel_camera_basis(cam.yaw, cam.pitch, right, up, dir);
    const float eye[3] = {
        cam.target[0] + dir[0] * cam.distance,
        cam.target[1] + dir[1] * cam.distance,
        cam.target[2] + dir[2] * cam.distance,
    };

    // Conservative 6-direction bucket back-face culling (opaque only).
    bool cull_bucket[6] = {};
    for (int f = 0; f < 6; ++f) {
        const int axis = f / 2;
        const bool pos = (f % 2 == 0);
        const bool ortho_back = pos ? (dir[axis] < -1e-5f) : (dir[axis] > 1e-5f);
        const bool persp_back = pos ? (eye[axis] <= slot.bounds_min[axis])
                                    : (eye[axis] >= slot.bounds_max[axis]);
        cull_bucket[f] = (cam.is_ortho() && ortho_back) ||
                         (cam.perspective_weight >= 0.999f && persp_back) ||
                         (ortho_back && persp_back);
    }

    pfn_glUseProgram(prog_);
    pfn_glUniformMatrix4fv(loc_mvp_, 1, GL_FALSE, mvp);
    if (loc_light_dir_ >= 0) pfn_glUniform3fv(loc_light_dir_, 1, ldir);
    pfn_glEnableVertexAttribArray((GLuint)loc_pos_);
    pfn_glEnableVertexAttribArray((GLuint)loc_color_);

    auto draw_buckets = [&](const VoxelFaceRange buckets[6], bool apply_bucket_cull) {
        pfn_glBindBuffer(GL_ARRAY_BUFFER, slot.vbo);
        pfn_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo_);
        for (int f = 0; f < 6; ++f) {
            if (buckets[f].quad_count == 0) continue;
            if (apply_bucket_cull && cull_bucket[f]) continue;
            if (loc_normal_ >= 0) pfn_glUniform3fv(loc_normal_, 1, kFaceNormals[f]);
            uint32_t remaining = buckets[f].quad_count;
            uint32_t q_off = buckets[f].first_quad;
            while (remaining > 0) {
                const uint32_t chunk = std::min(remaining, kMaxQuadsPerDraw);
                const std::uintptr_t base_byte = (std::uintptr_t)q_off * 4u * sizeof(VoxelVertex);
                pfn_glVertexAttribPointer((GLuint)loc_pos_, 3, GL_FLOAT, GL_FALSE,
                                          (GLsizei)sizeof(VoxelVertex),
                                          (const GLvoid*)base_byte);
                pfn_glVertexAttribPointer((GLuint)loc_color_, 4, GL_UNSIGNED_BYTE, GL_TRUE,
                                          (GLsizei)sizeof(VoxelVertex),
                                          (const GLvoid*)(base_byte + 12u));
                pfn_glDrawElements(GL_TRIANGLES, (GLsizei)(chunk * 6u),
                                   GL_UNSIGNED_SHORT, nullptr);
                q_off += chunk;
                remaining -= chunk;
            }
        }
    };

    // Pass 1: Opaque faces (bucket + hardware back-face culled).
    if (slot.byte_size > 0) {
        pfn_glDisable(GL_BLEND);
        pfn_glEnable(GL_CULL_FACE);
        pfn_glCullFace(GL_BACK);
        pfn_glFrontFace(GL_CCW);
        if (loc_unlit_ >= 0) pfn_glUniform1f(loc_unlit_, cam.unlit ? 1.0f : 0.0f);
        draw_buckets(slot.opaque_faces, true);
    }

    // Pass 2: Ground grid + XYZ axes.
    if (cam.show_grid) {
        if (!grid_valid_ || grid_dark_ != dark_theme || grid_scene_gen_ != scene_gen_)
            rebuild_grid(slot, dark_theme);
        if (grid_vert_count_ > 0) {
            pfn_glDisable(GL_CULL_FACE);
            pfn_glEnable(GL_BLEND);
            pfn_glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            pfn_glDepthMask(GL_FALSE);
            if (pfn_glLineWidth) pfn_glLineWidth(1.0f);
            if (loc_unlit_ >= 0) pfn_glUniform1f(loc_unlit_, 1.0f);
            pfn_glBindBuffer(GL_ARRAY_BUFFER, grid_vbo_);
            pfn_glVertexAttribPointer((GLuint)loc_pos_, 3, GL_FLOAT, GL_FALSE,
                                      (GLsizei)sizeof(VoxelVertex), (const GLvoid*)0);
            pfn_glVertexAttribPointer((GLuint)loc_color_, 4, GL_UNSIGNED_BYTE, GL_TRUE,
                                      (GLsizei)sizeof(VoxelVertex), (const GLvoid*)12u);
            pfn_glDrawArrays(GL_LINES, 0, grid_vert_count_);
            pfn_glDepthMask(GL_TRUE);
        }
    }

    // Pass 3: Translucent faces (two-sided, depth-tested against opaque, no depth write).
    if (slot.byte_size > 0 && slot.has_trans) {
        pfn_glEnable(GL_BLEND);
        pfn_glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        pfn_glDepthMask(GL_FALSE);
        pfn_glDisable(GL_CULL_FACE);
        if (loc_unlit_ >= 0) pfn_glUniform1f(loc_unlit_, cam.unlit ? 1.0f : 0.0f);
        draw_buckets(slot.trans_faces, false);
        pfn_glDepthMask(GL_TRUE);
    }

    pfn_glDisableVertexAttribArray((GLuint)loc_pos_);
    pfn_glDisableVertexAttribArray((GLuint)loc_color_);
    pfn_glDisable(GL_BLEND);
    pfn_glDisable(GL_DEPTH_TEST);
    pfn_glDisable(GL_CULL_FACE);
    pfn_glUseProgram(0);
    pfn_glBindBuffer(GL_ARRAY_BUFFER, 0);
    pfn_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

bool VoxelGlRenderer::ensure_fbo(int vp_w, int vp_h) {
    if (!fbo_supported_) return false;
    if (fbo_ && fbo_color_tex_ && fbo_depth_rbo_ && fbo_w_ == vp_w && fbo_h_ == vp_h)
        return true;

    destroy_fbo();
    pfn_glGenFramebuffers(1, &fbo_);
    pfn_glGenTextures(1, &fbo_color_tex_);
    pfn_glGenRenderbuffers(1, &fbo_depth_rbo_);
    if (!fbo_ || !fbo_color_tex_ || !fbo_depth_rbo_) {
        destroy_fbo();
        fbo_supported_ = false;
        return false;
    }

    pfn_glBindTexture(GL_TEXTURE_2D, fbo_color_tex_);
    pfn_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    pfn_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    pfn_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    pfn_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    pfn_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, vp_w, vp_h, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

    pfn_glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    pfn_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_2D, fbo_color_tex_, 0);

    static constexpr GLenum kDepthFmts[2] = {GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT16};
    bool ok = false;
    for (GLenum fmt : kDepthFmts) {
        pfn_glBindRenderbuffer(GL_RENDERBUFFER, fbo_depth_rbo_);
        pfn_glRenderbufferStorage(GL_RENDERBUFFER, fmt, vp_w, vp_h);
        pfn_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                      GL_RENDERBUFFER, fbo_depth_rbo_);
        if (pfn_glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
            ok = true;
            break;
        }
    }
    pfn_glBindRenderbuffer(GL_RENDERBUFFER, 0);
    if (!ok) {
        destroy_fbo();
        fbo_supported_ = false;
        return false;
    }
    fbo_w_ = vp_w;
    fbo_h_ = vp_h;
    fbo_dirty_ = true;
    return true;
}

void* VoxelGlRenderer::render_to_texture(const VoxelCamera& cam,
                                         int vp_w, int vp_h,
                                         bool dark_theme,
                                         const float bg_rgba[4],
                                         const float restore_clear_rgb[3]) {
    if (!ready_ || !fbo_supported_ || vp_w <= 0 || vp_h <= 0) return nullptr;

    FboCacheKey key;
    key.yaw = cam.yaw; key.pitch = cam.pitch; key.distance = cam.distance;
    key.target[0] = cam.target[0]; key.target[1] = cam.target[1]; key.target[2] = cam.target[2];
    key.fov_deg = cam.fov_deg; key.persp = cam.perspective_weight;
    key.unlit = cam.unlit; key.show_grid = cam.show_grid; key.dark = dark_theme;
    key.vp_w = vp_w; key.vp_h = vp_h;
    key.bg[0] = bg_rgba[0]; key.bg[1] = bg_rgba[1]; key.bg[2] = bg_rgba[2]; key.bg[3] = bg_rgba[3];
    key.scene_gen = scene_gen_;

    if (!fbo_dirty_ && fbo_color_tex_ && fbo_w_ == vp_w && fbo_h_ == vp_h &&
        fbo_key_.matches(key)) {
        return (void*)(uintptr_t)fbo_color_tex_;
    }

    GLint prev_fbo = 0;
    pfn_glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev_fbo);
    if (!ensure_fbo(vp_w, vp_h)) {
        pfn_glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prev_fbo);
        return nullptr;
    }

    pfn_glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    pfn_glViewport(0, 0, vp_w, vp_h);
    pfn_glDisable(GL_SCISSOR_TEST);
    pfn_glEnable(GL_DEPTH_TEST);
    pfn_glDepthFunc(GL_LESS);
    pfn_glDepthMask(GL_TRUE);
    pfn_glClearColor(bg_rgba[0], bg_rgba[1], bg_rgba[2], 1.0f);
    pfn_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    draw_scene_internal(cam, vp_w, vp_h, dark_theme);

    pfn_glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prev_fbo);
    pfn_glClearColor(restore_clear_rgb[0], restore_clear_rgb[1], restore_clear_rgb[2], 1.0f);

    fbo_key_ = key;
    fbo_dirty_ = false;
    return (void*)(uintptr_t)fbo_color_tex_;
}

void VoxelGlRenderer::draw(const VoxelCamera& cam,
                           int vp_x, int vp_y, int vp_w, int vp_h,
                           int sc_x, int sc_y, int sc_w, int sc_h,
                           bool dark_theme) {
    if (!ready_ || vp_w <= 0 || vp_h <= 0 || sc_w <= 0 || sc_h <= 0) return;

    pfn_glViewport(vp_x, vp_y, vp_w, vp_h);
    pfn_glEnable(GL_SCISSOR_TEST);
    pfn_glScissor(sc_x, sc_y, sc_w, sc_h);
    pfn_glEnable(GL_DEPTH_TEST);
    pfn_glDepthFunc(GL_LESS);
    pfn_glDepthMask(GL_TRUE);
    pfn_glClear(GL_DEPTH_BUFFER_BIT);

    draw_scene_internal(cam, vp_w, vp_h, dark_theme);
}

} // namespace pxb
