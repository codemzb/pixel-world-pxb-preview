// voxel_gl.h - OpenGL 2.1 (GLSL 1.20) real-time renderer for 2.5D/3D voxel meshes.
// Includes LRU frame VBO cache, conservative 6-direction bucket culling, and
// optional offscreen FBO static-frame caching.
#pragma once

#include "pxb_voxel.h"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace pxb {

class VoxelGlRenderer {
public:
    static constexpr size_t kMaxVboCacheBytes = 64u * 1024u * 1024u;
    static constexpr size_t kMaxVboSlots = 64u;

    VoxelGlRenderer() = default;
    ~VoxelGlRenderer() { shutdown(); }

    bool init();
    void shutdown();
    bool ready() const { return ready_; }
    bool has_fbo() const { return fbo_supported_; }

    // Switch active mesh to a cached frame VBO if present.
    bool select_cached_mesh(int frame_idx, size_t* out_vis_voxels = nullptr);
    // Upload mesh into the LRU VBO cache and make it active.
    void upload_mesh_cached(int frame_idx, const VoxelMesh& mesh);
    void clear_mesh();

    // Render into an offscreen FBO texture (cached across static frames).
    // Returns nullptr if FBOs are unsupported or incomplete (caller falls back to draw()).
    void* render_to_texture(const VoxelCamera& cam,
                            int vp_w, int vp_h,
                            bool dark_theme,
                            const float bg_rgba[4],
                            const float restore_clear_rgb[3]);

    // Direct draw into OpenGL lower-left viewport/scissor rectangles inside an ImGui callback.
    void draw(const VoxelCamera& cam,
              int vp_x, int vp_y, int vp_w, int vp_h,
              int sc_x, int sc_y, int sc_w, int sc_h,
              bool dark_theme);

private:
    struct VboSlot {
        int frame_idx = -1;
        unsigned int vbo = 0;
        size_t byte_size = 0;
        size_t vis_voxels = 0;
        VoxelFaceRange opaque_faces[6] = {};
        VoxelFaceRange trans_faces[6] = {};
        bool has_trans = false;
        float bounds_min[3] = {0.0f, 0.0f, 0.0f};
        float bounds_max[3] = {1.0f, 1.0f, 1.0f};
        float model_radius = 1.0f;
        uint64_t last_use = 0;
    };

    struct FboCacheKey {
        float yaw = 0.0f, pitch = 0.0f, distance = 0.0f;
        float target[3] = {0.0f, 0.0f, 0.0f};
        float fov_deg = 0.0f, persp = 0.0f;
        bool unlit = false, show_grid = false, dark = false;
        int vp_w = 0, vp_h = 0;
        float bg[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        uint64_t scene_gen = 0;

        bool matches(const FboCacheKey& o) const;
    };

    void rebuild_grid(const VboSlot& slot, bool dark_theme);
    void draw_scene_internal(const VoxelCamera& cam, int vp_w, int vp_h, bool dark_theme);
    bool ensure_fbo(int vp_w, int vp_h);
    void destroy_fbo();

    bool ready_ = false;
    bool fbo_supported_ = false;
    unsigned int prog_ = 0;
    unsigned int ibo_ = 0;
    unsigned int grid_vbo_ = 0;

    int loc_mvp_ = -1;
    int loc_normal_ = -1;
    int loc_light_dir_ = -1;
    int loc_unlit_ = -1;
    int loc_pos_ = -1;
    int loc_color_ = -1;

    std::vector<VboSlot> vbo_slots_;
    int active_slot_ = -1;
    size_t vbo_cache_bytes_ = 0;
    uint64_t vbo_tick_ = 0;
    uint64_t scene_gen_ = 0;

    int grid_vert_count_ = 0;
    bool grid_dark_ = true;
    bool grid_valid_ = false;
    uint64_t grid_scene_gen_ = UINT64_MAX;

    unsigned int fbo_ = 0;
    unsigned int fbo_color_tex_ = 0;
    unsigned int fbo_depth_rbo_ = 0;
    int fbo_w_ = 0;
    int fbo_h_ = 0;
    bool fbo_dirty_ = true;
    FboCacheKey fbo_key_;
};

} // namespace pxb
