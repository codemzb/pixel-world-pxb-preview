// app.h - immediate-mode application state and playback/cache coordination.
#pragma once

#include "pxb_cache.h"
#include "pxb_format.h"
#include "pxb_voxel.h"
#include "theme.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace pxb {

class Renderer;
class PrefetchPool;

class App {
public:
    App();
    ~App();

    // Takes path BY VALUE: callers pass elements of sibling_pxb(), which
    // refresh_siblings(true) may reallocate mid-call.
    bool load_file(std::string path);

    void tick(double dt_seconds);
    void stop_playback();

    bool has_document() const { return doc.ok(); }
    int frame_count() const { return doc.frame_count(); }

    int effective_frame_duration_ms(int frame_index) const {
        if (frame_index >= 0 && frame_index < frame_count() &&
            doc.frame_images[frame_index].duration_ms > 0)
            return doc.frame_images[frame_index].duration_ms;
        return (int)(1000.0 / (double)fps);
    }

    const std::vector<std::string>& sibling_pxb() const { return siblings_; }
    uint64_t siblings_version() const { return siblings_version_; }
    void refresh_siblings(bool force = false);

    // Non-blocking lookup; misses lazily spawn and enqueue background prefetch.
    std::shared_ptr<CachedMeta> sibling_meta(const std::string& path);
    bool prefetch_active() const;
    uint64_t prefetch_generation() const;

    const MetaCache& meta_cache() const { return meta_cache_; }

    void set_renderer(Renderer* r) { renderer_ = r; }
    bool frame_cache_maintenance();   // returns true if any GL textures were dropped

    std::function<void(PxbDocument&)> on_document_loaded;

    // Texture key ranges: frames 0..n-1, doc thumbnail -999, layer composite -888,
    // v1.4 active frame fallback -887, voxel CPU fallback -886,
    // v1.4/voxel filmstrip LRU [-947..-900], v1.4 active-frame LRU [-880..-817],
    // sibling thumbnails descending from -1000000. clear_document_textures()
    // drops everything >= kDocThumbTexKey.
    static constexpr int kDocThumbTexKey = -999;
    static constexpr int kLayerCompositeTexKey = -888;
    static constexpr int kV14ActiveTexKey = -887;
    static constexpr int kVoxelCpuTexKey = -886;
    static constexpr int kV14StripTexBase = -947;
    static constexpr int kV14StripSlots = 48;
    static constexpr int kV14FrameTexBase = -880;
    static constexpr int kV14FrameSlots = 64;
    static constexpr size_t kV14FrameCacheBytes = 32u * 1024u * 1024u;
    void mark_layers_changed();
    const RgbaImage* layer_composite_if_filtering();
    float layer_composite_scale() const;
    const RgbaImage* v14_active_frame(Renderer& renderer, int* out_key);
    void* v14_filmstrip_texture(Renderer& renderer, int frame_idx, int& gen_budget);

    bool ensure_voxel_mesh(Renderer& renderer);
    void* voxel_filmstrip_texture(Renderer& renderer, int frame_idx, int& gen_budget);
    const RgbaImage* voxel_cpu_frame(Renderer& renderer, int out_w, int out_h);
    void reset_voxel_camera(bool reset_angles = true);
    size_t voxel_visible_count() const { return voxel_vis_count_; }

    void set_view_mode(ViewMode mode);
    bool uses_spatial_viewport() const { return doc.is_spatial() || view_mode != ViewMode::Mode2D; }
    const VoxelScene* active_voxel_scene() const;

    // Public immediate-mode state read/written directly by the ImGui UI layer.
    PxbDocument doc;
    std::string current_path;
    int current_frame = 0;

    bool playing = false;
    float fps = 8.0f;
    double play_accum = 0.0;

    float zoom = 1.0f;
    static constexpr float kZoomMin = 0.05f;
    static constexpr float kZoomMax = 40.0f;
    bool fit_next_frame = false;
    float pan_x = 0.0f;
    float pan_y = 0.0f;

    std::string status_msg;
    int mem_working_mb = 0;
    int mem_private_mb = 0;
    char sibling_filter[256] = {0};
    bool show_about = false;   // non-Windows fallback ImGui About window

    bool show_list_panel = false;
    bool show_info_panel = false;
    bool show_minimap = true;
    bool view_config_applied = false;
    float list_panel_width = 0.0f;
    float info_panel_width = 0.0f;
    float minimap_off_x = 0.0f;
    float minimap_off_y = 0.0f;
    ThemeMode theme_mode = ThemeMode::System;
    ViewMode view_mode = ViewMode::Mode2D;
    VoxelCamera voxel_cam;
    bool filmstrip_pending = false;

private:
    void reset_document_state();
    void rebuild_layer_composite();
    bool ensure_promoted_voxel();

    std::string siblings_dir_;
    std::vector<std::string> siblings_;
    uint64_t siblings_version_ = 0;
    RgbaImage layer_composite_;
    bool layer_composite_dirty_ = true;

    struct FrameSlot {
        int frame_idx = -1;
        uint64_t last_use = 0;
    };
    RgbaImage v14_active_buf_;
    RgbaImage v14_frame_stub_;
    RgbaImage v14_strip_scratch_;
    uint64_t layer_vis_gen_ = 0;
    uint64_t v14_strip_tick_ = 0;
    std::vector<FrameSlot> v14_strip_slots_;
    uint64_t v14_frame_tick_ = 0;
    uint64_t v14_frame_vis_gen_ = UINT64_MAX;
    std::vector<FrameSlot> v14_frame_slots_;

    size_t voxel_vis_count_ = 0;
    int voxel_built_frame_ = -1;
    uint64_t voxel_built_vis_gen_ = UINT64_MAX;
    RgbaImage voxel_cpu_buf_;
    int voxel_cpu_frame_ = -1;
    uint64_t voxel_cpu_vis_gen_ = UINT64_MAX;
    int voxel_cpu_w_ = 0;
    int voxel_cpu_h_ = 0;
    VoxelCamera voxel_cpu_cam_{};

    VoxelScene promoted_voxel_;
    int promoted_frame_ = -1;
    uint64_t promoted_vis_gen_ = UINT64_MAX;
    bool promoted_has_cpu_frames_ = false;
    std::vector<RgbaImage> promoted_cpu_frames_;

    MetaCache meta_cache_;
    Renderer* renderer_ = nullptr;
    PrefetchPool* prefetch_ = nullptr;
};

} // namespace pxb
