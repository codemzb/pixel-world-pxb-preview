// app.cpp
#include "app.h"
#include "fileutil.h"
#include "i18n.h"
#include "image.h"
#include "pxb_reader.h"
#include "renderer.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

namespace pxb {

// CPU-only worker pool that warms MetaCache via partial decompression.
// Workers never touch GL; evicted texture keys are drained on the main thread.
class PrefetchPool {
public:
    PrefetchPool(MetaCache* c, int n) : cache_(c) {
        for (int i = 0; i < n; ++i) workers_.emplace_back([this] { run(); });
    }
    ~PrefetchPool() { stop(); }

    void enqueue(const std::string& path) {
        {
            std::lock_guard<std::mutex> lk(m_);
            if (!seen_.insert(path).second) return;
            q_.push_back(path);
            inflight_.fetch_add(1, std::memory_order_relaxed);
        }
        cv_.notify_one();
    }

    bool active() const { return inflight_.load(std::memory_order_relaxed) > 0; }
    uint64_t generation() const { return gen_.load(std::memory_order_relaxed); }

    void stop() {
        {
            std::lock_guard<std::mutex> lk(m_);
            if (stop_) return;
            stop_ = true;
        }
        cv_.notify_all();
        for (auto& t : workers_) if (t.joinable()) t.join();
    }

private:
    void run() {
        for (;;) {
            std::string p;
            {
                std::unique_lock<std::mutex> lk(m_);
                cv_.wait(lk, [this] { return stop_ || !q_.empty(); });
                if (stop_ && q_.empty()) return;
                p = std::move(q_.front());
                q_.pop_front();
            }
            bool ok = cache_->prefetch(p);
            gen_.fetch_add(1, std::memory_order_relaxed);
            inflight_.fetch_sub(1, std::memory_order_relaxed);
            if (ok) {
                std::lock_guard<std::mutex> lk(m_);
                seen_.erase(p);
            }
        }
    }

    MetaCache* cache_;
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<std::string> q_;
    std::set<std::string> seen_;
    std::vector<std::thread> workers_;
    std::atomic<int> inflight_{0};
    std::atomic<uint64_t> gen_{0};
    bool stop_ = false;
};

App::App() {
    refresh_siblings();
}

App::~App() { delete prefetch_; }

void App::refresh_siblings(bool force) {
    std::string dir = current_path.empty() ? "." : path_parent(current_path);
    bool dir_changed = (dir != siblings_dir_);
    if (!dir_changed && !force) return;
    siblings_dir_ = dir;
    // Only clear cache on directory change so same-folder switches stay warm.
    if (dir_changed) meta_cache_.clear();
    siblings_.clear();
    for (auto& e : list_directory(dir)) {
        if (!e.is_dir && is_pxb_file(e.name))
            siblings_.push_back(path_join(dir, e.name));
    }
    std::sort(siblings_.begin(), siblings_.end());
    ++siblings_version_;
}

std::shared_ptr<CachedMeta> App::sibling_meta(const std::string& path) {
    auto c = meta_cache_.find(path);
    if (!c) {
        if (!prefetch_) {
            int n = std::clamp((int)std::thread::hardware_concurrency() / 2, 1, 2);
            prefetch_ = new PrefetchPool(&meta_cache_, n);
        }
        prefetch_->enqueue(path);
    }
    return c;
}

bool App::prefetch_active() const {
    return prefetch_ && prefetch_->active();
}

uint64_t App::prefetch_generation() const {
    return prefetch_ ? prefetch_->generation() : 0;
}

bool App::frame_cache_maintenance() {
    std::vector<int> drops;
    meta_cache_.collect_dropped_textures(drops);
    if (renderer_ && !drops.empty()) {
        for (int k : drops) renderer_->drop_texture(k);
        return true;
    }
    return false;
}

void App::reset_document_state() {
    current_frame = 0;
    play_accum = 0.0;
    playing = (frame_count() > 1);
    zoom = 1.0f;
    fit_next_frame = true;
    pan_x = pan_y = 0.0f;
    layer_composite_ = RgbaImage{};
    layer_composite_dirty_ = true;
    v14_active_buf_ = RgbaImage{};
    v14_frame_stub_ = RgbaImage{};
    v14_strip_scratch_ = RgbaImage{};
    layer_vis_gen_ = 0;
    v14_strip_tick_ = 0;
    v14_strip_slots_.clear();
    v14_frame_tick_ = 0;
    v14_frame_vis_gen_ = UINT64_MAX;
    v14_frame_slots_.clear();
    filmstrip_pending = false;
    voxel_vis_count_ = doc.voxel ? doc.voxel->total_voxels : 0;
    voxel_built_frame_ = -1;
    voxel_built_vis_gen_ = UINT64_MAX;
    voxel_cpu_buf_ = RgbaImage{};
    voxel_cpu_frame_ = -1;
    voxel_cpu_vis_gen_ = UINT64_MAX;
    voxel_cpu_w_ = voxel_cpu_h_ = 0;
    promoted_voxel_ = VoxelScene{};
    promoted_frame_ = -1;
    promoted_vis_gen_ = UINT64_MAX;
    promoted_has_cpu_frames_ = false;
    promoted_cpu_frames_.clear();
    if (doc.voxel) {
        view_mode = doc.voxel->is_25d ? ViewMode::Mode25D : ViewMode::Mode3D;
        voxel_camera_apply_mode(*doc.voxel, view_mode, voxel_cam, true);
    } else {
        view_mode = ViewMode::Mode2D;
    }
}

void App::rebuild_layer_composite() {
    layer_composite_ = RgbaImage{};
    int w = 0, h = 0;
    for (const auto& ly : doc.layers) {
        if (!ly.preview.empty()) { w = ly.preview.width; h = ly.preview.height; break; }
    }
    if (w <= 0 || h <= 0) { layer_composite_dirty_ = false; return; }
    layer_composite_.width = w;
    layer_composite_.height = h;
    const size_t n = (size_t)w * h;
    layer_composite_.pixels.assign(n * 4, 0);
    for (const auto& ly : doc.layers) {
        if (!ly.visible || ly.preview.empty() ||
            ly.preview.width != w || ly.preview.height != h ||
            ly.preview.pixels.size() < n * 4) continue;
        const uint8_t* s = ly.preview.pixels.data();
        uint8_t* d = layer_composite_.pixels.data();
        for (size_t i = 0; i < n; ++i, s += 4, d += 4) {
            if (s[3] == 0) continue;
            if (s[3] == 255) { memcpy(d, s, 4); continue; }
            const float sa = s[3] / 255.0f;
            const float da = d[3] / 255.0f;
            const float oa = sa + da * (1.0f - sa);
            for (int k = 0; k < 3; ++k)
                d[k] = (uint8_t)((s[k] * sa + d[k] * da * (1.0f - sa)) / oa + 0.5f);
            d[3] = (uint8_t)(oa * 255.0f + 0.5f);
        }
    }
    layer_composite_dirty_ = false;
}

void App::mark_layers_changed() {
    layer_composite_dirty_ = true;
    ++layer_vis_gen_;
    for (auto& sl : v14_strip_slots_) sl.frame_idx = -1;
    for (auto& sl : v14_frame_slots_) sl.frame_idx = -1;
    if (renderer_) {
        renderer_->drop_texture(kLayerCompositeTexKey);
        if (renderer_->has_voxel_gl()) renderer_->voxel_gl().clear_mesh();
    }
}

const RgbaImage* App::v14_active_frame(Renderer& renderer, int* out_key) {
    if (!doc.v14 || frame_count() <= 0) return nullptr;
    const int fi = std::clamp(current_frame, 0, frame_count() - 1);
    const size_t frame_bytes = (size_t)doc.v14->width * (size_t)doc.v14->height * 4u;
    const int slot_cap = (frame_bytes > 0)
        ? std::clamp((int)(kV14FrameCacheBytes / frame_bytes), 1, kV14FrameSlots)
        : 1;
    if ((int)v14_frame_slots_.size() != slot_cap) {
        for (int i = 0; i < (int)v14_frame_slots_.size(); ++i)
            renderer.drop_texture(kV14FrameTexBase + i);
        v14_frame_slots_.assign((size_t)slot_cap, FrameSlot{});
        v14_frame_vis_gen_ = layer_vis_gen_;
    } else if (v14_frame_vis_gen_ != layer_vis_gen_) {
        for (auto& sl : v14_frame_slots_) sl.frame_idx = -1;
        v14_frame_vis_gen_ = layer_vis_gen_;
    }

    ++v14_frame_tick_;
    for (int i = 0; i < slot_cap; ++i) {
        if (v14_frame_slots_[i].frame_idx == fi) {
            v14_frame_slots_[i].last_use = v14_frame_tick_;
            if (out_key) *out_key = kV14FrameTexBase + i;
            v14_frame_stub_.width = doc.v14->width;
            v14_frame_stub_.height = doc.v14->height;
            return &v14_frame_stub_;
        }
    }

    int victim = 0;
    for (int i = 1; i < slot_cap; ++i) {
        if (v14_frame_slots_[i].frame_idx < 0) { victim = i; break; }
        if (v14_frame_slots_[i].last_use < v14_frame_slots_[victim].last_use) victim = i;
    }

    std::vector<bool> vis;
    vis.reserve(doc.layers.size());
    for (const auto& ly : doc.layers) vis.push_back(ly.visible);
    if (!render_v14_frame(*doc.v14, fi, &vis, v14_active_buf_)) return nullptr;
    renderer.update_texture(v14_active_buf_, kV14FrameTexBase + victim);
    v14_frame_slots_[victim] = { fi, v14_frame_tick_ };
    if (out_key) *out_key = kV14FrameTexBase + victim;
    return &v14_active_buf_;
}

void* App::v14_filmstrip_texture(Renderer& renderer, int frame_idx, int& gen_budget) {
    if (!doc.v14 || frame_idx < 0 || frame_idx >= frame_count()) return nullptr;
    if ((int)v14_strip_slots_.size() != kV14StripSlots)
        v14_strip_slots_.assign(kV14StripSlots, FrameSlot{});

    ++v14_strip_tick_;
    int slot = -1;
    for (int i = 0; i < kV14StripSlots; ++i) {
        if (v14_strip_slots_[i].frame_idx == frame_idx) {
            v14_strip_slots_[i].last_use = v14_strip_tick_;
            slot = i;
            break;
        }
    }
    if (slot >= 0)
        return renderer.texture_by_key(kV14StripTexBase + slot);

    if (gen_budget <= 0) {
        filmstrip_pending = true;
        return nullptr;
    }
    --gen_budget;

    // Pick empty or least-recently-used slot.
    int victim = 0;
    for (int i = 1; i < kV14StripSlots; ++i) {
        if (v14_strip_slots_[i].frame_idx < 0) { victim = i; break; }
        if (v14_strip_slots_[i].last_use < v14_strip_slots_[victim].last_use) victim = i;
    }
    std::vector<bool> vis;
    vis.reserve(doc.layers.size());
    for (const auto& ly : doc.layers) vis.push_back(ly.visible);
    if (!render_v14_frame(*doc.v14, frame_idx, &vis, v14_strip_scratch_)) return nullptr;
    RgbaImage thumb = fit_square_nearest(v14_strip_scratch_, 128);
    void* tex = renderer.update_texture(thumb, kV14StripTexBase + victim);
    v14_strip_slots_[victim] = { frame_idx, v14_strip_tick_ };
    return tex;
}

const VoxelScene* App::active_voxel_scene() const {
    if (doc.voxel) return doc.voxel.get();
    return promoted_voxel_.frames.empty() ? nullptr : &promoted_voxel_;
}

bool App::ensure_promoted_voxel() {
    if (doc.voxel) return true;
    if (!has_document()) return false;
    const int n = frame_count();
    const int fi = (n > 0) ? std::clamp(current_frame, 0, n - 1) : 0;
    if (promoted_frame_ == fi && promoted_vis_gen_ == layer_vis_gen_ &&
        !promoted_voxel_.frames.empty())
        return true;

    const bool first_build = (promoted_frame_ < 0);
    RgbaImage scratch;
    const RgbaImage* src = nullptr;

    if (doc.v14 && n > 0) {
        std::vector<bool> vis;
        vis.reserve(doc.layers.size());
        for (const auto& ly : doc.layers) vis.push_back(ly.visible);
        if (render_v14_frame(*doc.v14, fi, &vis, scratch))
            src = &scratch;
    } else if (const RgbaImage* comp = layer_composite_if_filtering()) {
        src = comp;
    } else {
        if (!promoted_has_cpu_frames_) {
            promoted_has_cpu_frames_ = true;
            ReadResult r = read_pxb_file(current_path);
            if (r.ok()) {
                for (auto& fr : r.doc.frame_images) {
                    if (!fr.image.pixels.empty())
                        promoted_cpu_frames_.push_back(std::move(fr.image));
                }
                if (promoted_cpu_frames_.empty() && !r.doc.thumbnail.pixels.empty())
                    promoted_cpu_frames_.push_back(std::move(r.doc.thumbnail));
            }
        }
        if (!promoted_cpu_frames_.empty()) {
            const size_t idx = ((size_t)fi < promoted_cpu_frames_.size()) ? (size_t)fi : 0u;
            src = &promoted_cpu_frames_[idx];
        }
    }

    if (!src || src->empty()) return false;
    const bool ground_plane = (doc.scene.source_plane == "ground");
    if (!build_voxel_scene_from_rgba(*src, ground_plane, 512, promoted_voxel_))
        return false;

    promoted_frame_ = fi;
    promoted_vis_gen_ = layer_vis_gen_;
    voxel_built_frame_ = -1;
    voxel_cpu_frame_ = -1;
    if (first_build && promoted_voxel_.bounds_valid)
        voxel_camera_apply_mode(promoted_voxel_, view_mode, voxel_cam, true);
    return true;
}

void App::set_view_mode(ViewMode mode) {
    if (mode == view_mode) return;
    const ViewMode prev = view_mode;
    view_mode = mode;
    if (doc.voxel) {
        voxel_camera_apply_mode(*doc.voxel, mode, voxel_cam, true);
    } else if (mode != ViewMode::Mode2D) {
        const bool entering_spatial = (prev == ViewMode::Mode2D);
        if (ensure_promoted_voxel() && entering_spatial)
            voxel_camera_apply_mode(promoted_voxel_, mode, voxel_cam, true);
        else if (active_voxel_scene())
            voxel_camera_apply_mode(*active_voxel_scene(), mode, voxel_cam, true);
        if (entering_spatial) {
            voxel_built_frame_ = -1;
            voxel_cpu_frame_ = -1;
        }
    }
}

bool App::ensure_voxel_mesh(Renderer& renderer) {
    if (!has_document()) return false;
    const bool native = (doc.voxel != nullptr);
    if (!native && view_mode == ViewMode::Mode2D) return false;
    if (native && frame_count() <= 0) return false;

    const int fi = (frame_count() > 0) ? std::clamp(current_frame, 0, frame_count() - 1) : 0;
    if (voxel_built_frame_ == fi && voxel_built_vis_gen_ == layer_vis_gen_)
        return true;

    if (renderer.has_voxel_gl()) {
        if (voxel_built_vis_gen_ != layer_vis_gen_) {
            renderer.voxel_gl().clear_mesh();
        } else if (renderer.voxel_gl().select_cached_mesh(fi, &voxel_vis_count_)) {
            voxel_built_frame_ = fi;
            return true;
        }

        if (!native && !ensure_promoted_voxel()) return false;
        const VoxelScene& scene = native ? *doc.voxel : promoted_voxel_;
        const int scene_fi = native ? fi : 0;
        std::vector<bool> vis;
        if (native) {
            vis.reserve(doc.layers.size());
            for (const auto& ly : doc.layers) vis.push_back(ly.visible);
        }
        VoxelMesh mesh;
        if (!build_voxel_mesh(scene, scene_fi, native ? &vis : nullptr, mesh))
            return false;
        renderer.voxel_gl().upload_mesh_cached(fi, mesh);
        voxel_vis_count_ = mesh.visible_voxel_count;
        // `mesh` goes out of scope immediately, freeing CPU vertex memory.
    } else {
        if (!native && !ensure_promoted_voxel()) return false;
        voxel_vis_count_ = native ? doc.voxel->total_voxels : promoted_voxel_.total_voxels;
    }

    voxel_built_frame_ = fi;
    voxel_built_vis_gen_ = layer_vis_gen_;
    return true;
}

void* App::voxel_filmstrip_texture(Renderer& renderer, int frame_idx, int& gen_budget) {
    if (!doc.voxel || frame_idx < 0 || frame_idx >= frame_count()) return nullptr;
    if ((int)v14_strip_slots_.size() != kV14StripSlots)
        v14_strip_slots_.assign(kV14StripSlots, FrameSlot{});

    ++v14_strip_tick_;
    int slot = -1;
    for (int i = 0; i < kV14StripSlots; ++i) {
        if (v14_strip_slots_[i].frame_idx == frame_idx) {
            v14_strip_slots_[i].last_use = v14_strip_tick_;
            slot = i;
            break;
        }
    }
    if (slot >= 0)
        return renderer.texture_by_key(kV14StripTexBase + slot);

    if (gen_budget <= 0) {
        filmstrip_pending = true;
        return nullptr;
    }
    --gen_budget;

    int victim = 0;
    for (int i = 1; i < kV14StripSlots; ++i) {
        if (v14_strip_slots_[i].frame_idx < 0) { victim = i; break; }
        if (v14_strip_slots_[i].last_use < v14_strip_slots_[victim].last_use) victim = i;
    }
    std::vector<bool> vis;
    vis.reserve(doc.layers.size());
    for (const auto& ly : doc.layers) vis.push_back(ly.visible);
    if (!render_voxel_cpu(*doc.voxel, frame_idx, &vis, 128, 128, nullptr, v14_strip_scratch_))
        return nullptr;
    void* tex = renderer.update_texture(v14_strip_scratch_, kV14StripTexBase + victim);
    v14_strip_slots_[victim] = { frame_idx, v14_strip_tick_ };
    return tex;
}

const RgbaImage* App::voxel_cpu_frame(Renderer& renderer, int out_w, int out_h) {
    if (!has_document() || out_w <= 0 || out_h <= 0) return nullptr;
    const bool native = (doc.voxel != nullptr);
    if (!native) {
        if (view_mode == ViewMode::Mode2D) return nullptr;
        if (!ensure_promoted_voxel()) return nullptr;
    } else if (frame_count() <= 0) {
        return nullptr;
    }

    const int fi = (frame_count() > 0) ? std::clamp(current_frame, 0, frame_count() - 1) : 0;
    const bool cam_same =
        voxel_cpu_cam_.yaw == voxel_cam.yaw &&
        voxel_cpu_cam_.pitch == voxel_cam.pitch &&
        voxel_cpu_cam_.distance == voxel_cam.distance &&
        voxel_cpu_cam_.target[0] == voxel_cam.target[0] &&
        voxel_cpu_cam_.target[1] == voxel_cam.target[1] &&
        voxel_cpu_cam_.target[2] == voxel_cam.target[2] &&
        voxel_cpu_cam_.unlit == voxel_cam.unlit &&
        voxel_cpu_cam_.perspective_weight == voxel_cam.perspective_weight;
    if (voxel_cpu_frame_ != fi || voxel_cpu_vis_gen_ != layer_vis_gen_ ||
        voxel_cpu_w_ != out_w || voxel_cpu_h_ != out_h || !cam_same ||
        voxel_cpu_buf_.pixels.empty()) {
        const VoxelScene& scene = native ? *doc.voxel : promoted_voxel_;
        const int scene_fi = native ? fi : 0;
        std::vector<bool> vis;
        if (native) {
            vis.reserve(doc.layers.size());
            for (const auto& ly : doc.layers) vis.push_back(ly.visible);
        }
        if (!render_voxel_cpu(scene, scene_fi, native ? &vis : nullptr,
                              out_w, out_h, &voxel_cam, voxel_cpu_buf_))
            return nullptr;
        renderer.update_texture(voxel_cpu_buf_, kVoxelCpuTexKey);
        voxel_cpu_frame_ = fi;
        voxel_cpu_vis_gen_ = layer_vis_gen_;
        voxel_cpu_w_ = out_w;
        voxel_cpu_h_ = out_h;
        voxel_cpu_cam_ = voxel_cam;
    }
    return &voxel_cpu_buf_;
}

void App::reset_voxel_camera(bool reset_angles) {
    const VoxelScene* vs = active_voxel_scene();
    if (!vs) return;
    if (reset_angles)
        voxel_camera_apply_mode(*vs, view_mode, voxel_cam, true);
    else
        voxel_camera_fit(*vs, voxel_cam, false);
}

const RgbaImage* App::layer_composite_if_filtering() {
    if (!doc.has_layer_previews()) return nullptr;
    bool filtering = false;
    for (const auto& ly : doc.layers) {
        if (!ly.visible && !ly.preview.empty()) { filtering = true; break; }
    }
    if (!filtering) return nullptr;
    if (layer_composite_dirty_ || layer_composite_.empty())
        rebuild_layer_composite();
    return &layer_composite_;
}

float App::layer_composite_scale() const {
    if (layer_composite_.empty()) return 1.0f;
    int full_w = !doc.frame_images.empty() ? doc.frame_images[0].image.width
                                           : doc.thumbnail.width;
    return full_w > 0 ? (float)full_w / (float)layer_composite_.width : 1.0f;
}

bool App::load_file(std::string path) {
    if (!is_pxb_file(path)) {
        status_msg = std::string(tr(Str::StatusNotPxb)) + path;
        return false;
    }
    ReadResult r = read_pxb_file(path);
    if (!r.ok()) {
        status_msg = std::string(tr(Str::StatusFailed)) +
                     (r.error.empty() ? tr(Str::StatusUnknownErr) : r.error);
        return false;
    }
    doc = std::move(r.doc);
    current_path = path;
    refresh_siblings(true);
    reset_document_state();
    char buf[512];
    snprintf(buf, sizeof(buf), tr(Str::StatusLoadedFmt),
             path_filename(path).c_str(), frame_count(), (int)doc.layers.size());
    status_msg = buf;
    if (on_document_loaded) on_document_loaded(doc);
    return true;
}

void App::tick(double dt) {
    if (!playing || frame_count() <= 1) return;
    play_accum += dt;
    double frame_dur = effective_frame_duration_ms(current_frame) / 1000.0;
    while (play_accum >= frame_dur) {
        play_accum -= frame_dur;
        current_frame = (current_frame + 1) % frame_count();
    }
}

void App::stop_playback() {
    playing = false;
    current_frame = 0;
    play_accum = 0.0;
}

} // namespace pxb
