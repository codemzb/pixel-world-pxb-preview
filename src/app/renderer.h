// renderer.h - SDL3 window + OpenGL 2.1 + Dear ImGui backend.
#pragma once

#include "pxb_format.h"
#include "theme.h"
#include "voxel_gl.h"
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>

struct SDL_Window;
struct SDL_GLContextState;
struct ImGuiContext;

namespace pxb {

class Renderer {
public:
    Renderer();
    ~Renderer();

    bool init(int width, int height, const std::string& title, std::string& err);
    void shutdown();

    bool poll_events(int wait_ms, bool& had_events, bool& motion_only);
    void begin_frame();
    void end_frame();

    bool is_minimized() const;
    bool want_text_input() const;
    bool any_mouse_down() const;
    bool any_item_active() const;

    std::function<void(const std::string&)> on_drop_file;

    // Upload (cached by key) RGBA image to a GL_NEAREST texture.
    void* texture_for(const RgbaImage& img, int key = -1);
    // Lookup an already-uploaded texture by key without touching CPU pixels.
    void* texture_by_key(int key) const;
    // Replace pixel contents of an existing texture key in-place (glTexSubImage2D when size matches).
    void* update_texture(const RgbaImage& img, int key);
    // Persistent 2x2 GL_REPEAT checkerboard texture for transparent pixels.
    void* checker_texture(bool dark);
    void upload_and_discard(RgbaImage& img, int key = -1);
    void upload_document(PxbDocument& doc);
    void drop_texture(int key);

    // Drop only document textures (keys >= kDocThumbTexKey), keeping sibling thumbnails.
    void clear_document_textures();

    void* window_handle() const { return (void*)window_; }
    bool apply_theme(ThemeMode mode);   // returns true if effective theme changed

    VoxelGlRenderer& voxel_gl() { return voxel_gl_; }
    bool has_voxel_gl() const { return depth_bits_ > 0 && voxel_gl_.ready(); }
    const float* clear_rgb() const { return clear_rgb_; }

private:
    struct TexEntry {
        unsigned int id = 0;
        int w = 0;
        int h = 0;
    };

    void clear_textures();
    void rebuild_fonts();
    void sync_titlebar_theme(bool dark);

    SDL_Window* window_ = nullptr;
    SDL_GLContextState* gl_ = nullptr;
    ImGuiContext* imgui_ctx_ = nullptr;
    bool gl3_backend_ready_ = false;
    bool vsync_ok_ = true;
    int depth_bits_ = 0;
    uint64_t last_present_ms_ = 0;
    float dpi_scale_ = 1.0f;
    float clear_rgb_[3] = {0.094f, 0.098f, 0.114f};
    ThemeMode applied_theme_ = ThemeMode::Dark;
    std::unordered_map<int, TexEntry> tex_cache_;
    VoxelGlRenderer voxel_gl_;
};

} // namespace pxb
