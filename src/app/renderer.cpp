// renderer.cpp
#include "renderer.h"
#include "app.h"
#include "gl_loader.h"
#include "i18n.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl3.h"

#include <SDL3/SDL.h>
#include <cmath>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace pxb {

namespace {
constexpr int kCheckerDarkKey  = -1001;
constexpr int kCheckerLightKey = -1002;
}

Renderer::Renderer() = default;
Renderer::~Renderer() { shutdown(); }

bool Renderer::init(int width, int height, const std::string& title, std::string& err) {
    err.clear();
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        err = std::string("SDL_Init(VIDEO) failed: ") + SDL_GetError();
        return false;
    }

    // OpenGL 2.1 + GLSL 1.20 for maximum compatibility (VMs, RDP, old GPUs).
    // Request a depth buffer for 2.5D/3D voxel rendering, falling back 24 -> 16 -> 0.
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    // Pre-multiply window size by display scale on non-Apple platforms (Apple
    // uses logical points; multiplying there would double the window size).
    float create_scale = 1.0f;
#ifndef __APPLE__
    if (SDL_DisplayID did = SDL_GetPrimaryDisplay(); did != 0) {
        if (float s = SDL_GetDisplayContentScale(did); s > 0.0f) create_scale = s;
    }
#endif
    const int win_w = (int)lroundf((float)width * create_scale);
    const int win_h = (int)lroundf((float)height * create_scale);
    const int depth_candidates[3] = {24, 16, 0};
    for (int d : depth_candidates) {
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, d);
        window_ = SDL_CreateWindow(title.c_str(), win_w, win_h,
                                   SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE |
                                   SDL_WINDOW_HIGH_PIXEL_DENSITY);
        if (!window_) continue;
        gl_ = SDL_GL_CreateContext(window_);
        if (gl_) {
            depth_bits_ = d;
            break;
        }
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }
    if (!window_ || !gl_) {
        err = std::string("SDL_GL_CreateContext failed (no OpenGL 2.1 driver?): ") + SDL_GetError();
        return false;
    }
    if (!SDL_GL_MakeCurrent(window_, gl_)) {
        err = std::string("SDL_GL_MakeCurrent failed: ") + SDL_GetError();
        return false;
    }
    vsync_ok_ = SDL_GL_SetSwapInterval(1);

    if (!gl_loader_init()) {
        err = "gl_loader_init failed: missing required GL 1.1 entry points";
        return false;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    imgui_ctx_ = ImGui::GetCurrentContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;   // all windows use NoSavedSettings; never write imgui.ini

    {
        SDL_DisplayID did = SDL_GetDisplayForWindow(window_);
        float scale = (did != 0) ? SDL_GetDisplayContentScale(did) : 1.0f;
        dpi_scale_ = (scale > 0.0f) ? scale : 1.0f;
#ifndef __APPLE__
        if (fabsf(dpi_scale_ - create_scale) > 0.001f) {
            SDL_SetWindowSize(window_,
                              (int)lroundf((float)width * dpi_scale_),
                              (int)lroundf((float)height * dpi_scale_));
        }
#endif
    }

    // Studio layout metrics applied BEFORE ScaleAllSizes so DPI scales them all.
    {
        ImGuiStyle& st = ImGui::GetStyle();
        st.WindowPadding     = ImVec2(10.0f, 8.0f);
        st.FramePadding      = ImVec2(9.0f, 5.0f);
        st.ItemSpacing       = ImVec2(8.0f, 6.0f);
        st.ItemInnerSpacing  = ImVec2(6.0f, 4.0f);
        st.WindowRounding    = 0.0f;
        st.ChildRounding     = 0.0f;
        st.FrameRounding     = 6.0f;
        st.PopupRounding     = 8.0f;
        st.GrabRounding      = 4.0f;
        st.ScrollbarRounding = 6.0f;
        st.WindowBorderSize  = 0.0f;
        st.ChildBorderSize   = 0.0f;
        st.PopupBorderSize   = 1.0f;
        st.FrameBorderSize   = 0.0f;
        st.GrabMinSize       = 10.0f;
        st.ScrollbarSize     = 10.0f;
        st.ScaleAllSizes(dpi_scale_);
    }

    // IMPORTANT: ImGui_ImplOpenGL3_Init MUST precede rebuild_fonts(), which
    // uploads the font atlas via the backend's GL function pointers.
    ImGui_ImplSDL3_InitForOpenGL(window_, gl_);
    if (!ImGui_ImplOpenGL3_Init("#version 120")) {
        err = "ImGui_ImplOpenGL3_Init failed (GLSL 1.20 shader compile error)";
        return false;
    }
    gl3_backend_ready_ = true;

    if (depth_bits_ > 0)
        voxel_gl_.init();

    rebuild_fonts();   // builds, uploads to GPU, and clears CPU atlas data

    apply_theme(ThemeMode::System);
    sync_titlebar_theme(is_dark_theme(applied_theme_));
    int pw = 0, ph = 0;
    SDL_GetWindowSizeInPixels(window_, &pw, &ph);
    pfn_glViewport(0, 0, pw, ph);
    return true;
}

void Renderer::rebuild_fonts() {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();

    const float font_size = floorf(16.0f * dpi_scale_ + 0.5f);

    // Common-use CJK subset (~2500 glyphs) + all zh UI strings. Avoid the full
    // 0x4E00-0x9FFF range (~21k glyphs), which adds ~0.6s startup cost.
    static const ImWchar base_ranges[] = {
        0x0020, 0x007F,   // ASCII
        0x2018, 0x2026,   // smart quotes / ellipsis
        0x3000, 0x303F,   // CJK symbols & punctuation
        0xFF00, 0xFFEF,   // fullwidth / halfwidth forms
        0,
    };
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(base_ranges);
    builder.AddRanges(io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
    auto [zs, zn] = zh_strings();
    for (size_t i = 0; i < zn; ++i) builder.AddText(zs[i]);
    static ImVector<ImWchar> glyph_ranges;
    glyph_ranges.clear();
    builder.BuildRanges(&glyph_ranges);

#if defined(_WIN32)
    const char* candidates[] = {
        "C:/Windows/Fonts/msyh.ttc",
        "C:/Windows/Fonts/msyh.ttf",
        "C:/Windows/Fonts/msyhbd.ttc",
        "C:/Windows/Fonts/simhei.ttf",
        "C:/Windows/Fonts/simsun.ttc",
        "C:/Windows/Fonts/Deng.ttf",
    };
#elif defined(__APPLE__)
    const char* candidates[] = {
        "/System/Library/Fonts/PingFang.ttc",
        "/System/Library/Fonts/Hiragino Sans GB.ttc",
        "/System/Library/Fonts/Supplemental/Songti.ttc",
        "/System/Library/Fonts/STHeiti Light.ttc",
    };
#else
    const char* candidates[] = {
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    };
#endif

    ImFont* cjk = nullptr;
    for (const char* path : candidates) {
        cjk = io.Fonts->AddFontFromFileTTF(path, font_size, nullptr, glyph_ranges.Data);
        if (cjk) break;
    }
    if (cjk) io.Fonts->Build();

    if (gl3_backend_ready_ && imgui_ctx_ && ImGui::GetCurrentContext()) {
        ImGui_ImplOpenGL3_DestroyFontsTexture();
        ImGui_ImplOpenGL3_CreateFontsTexture();
        io.Fonts->ClearTexData();
    }
}

void Renderer::sync_titlebar_theme(bool dark) {
#ifdef _WIN32
    if (!window_) return;
    HWND hwnd = (HWND)SDL_GetPointerProperty(
        SDL_GetWindowProperties(window_), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
    if (!hwnd) return;
    using DwmSetAttrFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    static DwmSetAttrFn s_fn = []() -> DwmSetAttrFn {
        HMODULE mod = LoadLibraryW(L"dwmapi.dll");
        return mod ? (DwmSetAttrFn)GetProcAddress(mod, "DwmSetWindowAttribute") : nullptr;
    }();
    if (!s_fn) return;
    BOOL use_dark = dark ? TRUE : FALSE;
    // DWMWA_USE_IMMERSIVE_DARK_MODE: 20 on Win10 2004+/Win11, 19 on older Win10.
    if (FAILED(s_fn(hwnd, 20, &use_dark, sizeof(use_dark))))
        s_fn(hwnd, 19, &use_dark, sizeof(use_dark));
#else
    (void)dark;
#endif
}

bool Renderer::apply_theme(ThemeMode mode) {
    const bool dark = is_dark_theme(mode);
    const ThemeMode resolved = dark ? ThemeMode::Dark : ThemeMode::Light;
    if (resolved == applied_theme_) return false;
    applied_theme_ = resolved;

    ImGuiStyle& st = ImGui::GetStyle();
    struct ColorEntry { ImGuiCol idx; ImVec4 col; };
    if (dark) {
        ImGui::StyleColorsDark(&st);
        static const ColorEntry kDarkPalette[] = {
            { ImGuiCol_Text,                   {0.925f, 0.933f, 0.957f, 1.00f} },
            { ImGuiCol_TextDisabled,           {0.541f, 0.565f, 0.627f, 1.00f} },
            { ImGuiCol_WindowBg,               {0.094f, 0.098f, 0.114f, 1.00f} },
            { ImGuiCol_ChildBg,                {0.000f, 0.000f, 0.000f, 0.00f} },
            { ImGuiCol_PopupBg,                {0.125f, 0.137f, 0.169f, 1.00f} },
            { ImGuiCol_Border,                 {0.204f, 0.220f, 0.275f, 1.00f} },
            { ImGuiCol_BorderShadow,           {0.000f, 0.000f, 0.000f, 0.00f} },
            { ImGuiCol_FrameBg,                {0.145f, 0.153f, 0.180f, 1.00f} },
            { ImGuiCol_FrameBgHovered,         {0.176f, 0.188f, 0.224f, 1.00f} },
            { ImGuiCol_FrameBgActive,          {0.204f, 0.220f, 0.267f, 1.00f} },
            { ImGuiCol_TitleBg,                {0.094f, 0.098f, 0.114f, 1.00f} },
            { ImGuiCol_TitleBgActive,          {0.110f, 0.118f, 0.133f, 1.00f} },
            { ImGuiCol_TitleBgCollapsed,       {0.094f, 0.098f, 0.114f, 0.85f} },
            { ImGuiCol_MenuBarBg,              {0.094f, 0.098f, 0.114f, 1.00f} },
            { ImGuiCol_ScrollbarBg,            {0.000f, 0.000f, 0.000f, 0.00f} },
            { ImGuiCol_ScrollbarGrab,          {0.227f, 0.243f, 0.290f, 1.00f} },
            { ImGuiCol_ScrollbarGrabHovered,   {0.290f, 0.310f, 0.369f, 1.00f} },
            { ImGuiCol_ScrollbarGrabActive,    {0.353f, 0.380f, 0.455f, 1.00f} },
            { ImGuiCol_CheckMark,              {0.322f, 0.510f, 0.961f, 1.00f} },
            { ImGuiCol_SliderGrab,             {0.322f, 0.510f, 0.961f, 1.00f} },
            { ImGuiCol_SliderGrabActive,       {0.420f, 0.588f, 0.980f, 1.00f} },
            { ImGuiCol_Button,                 {0.165f, 0.173f, 0.200f, 1.00f} },
            { ImGuiCol_ButtonHovered,          {0.208f, 0.220f, 0.259f, 1.00f} },
            { ImGuiCol_ButtonActive,           {0.243f, 0.259f, 0.306f, 1.00f} },
            { ImGuiCol_Header,                 {0.161f, 0.224f, 0.353f, 1.00f} },
            { ImGuiCol_HeaderHovered,          {0.173f, 0.188f, 0.227f, 1.00f} },
            { ImGuiCol_HeaderActive,           {0.196f, 0.278f, 0.447f, 1.00f} },
            { ImGuiCol_Separator,              {0.180f, 0.188f, 0.220f, 1.00f} },
            { ImGuiCol_SeparatorHovered,       {0.322f, 0.510f, 0.961f, 1.00f} },
            { ImGuiCol_SeparatorActive,        {0.420f, 0.588f, 0.980f, 1.00f} },
            { ImGuiCol_TextSelectedBg,         {0.322f, 0.510f, 0.961f, 0.35f} },
            { ImGuiCol_NavHighlight,           {0.322f, 0.510f, 0.961f, 0.85f} },
            { ImGuiCol_ModalWindowDimBg,       {0.000f, 0.000f, 0.000f, 0.45f} },
        };
        for (const auto& e : kDarkPalette) st.Colors[e.idx] = e.col;
    } else {
        ImGui::StyleColorsLight(&st);
        static const ColorEntry kLightPalette[] = {
            { ImGuiCol_Text,                   {0.110f, 0.122f, 0.149f, 1.00f} },
            { ImGuiCol_TextDisabled,           {0.408f, 0.439f, 0.502f, 1.00f} },
            { ImGuiCol_WindowBg,               {0.945f, 0.949f, 0.961f, 1.00f} },
            { ImGuiCol_ChildBg,                {0.000f, 0.000f, 0.000f, 0.00f} },
            { ImGuiCol_PopupBg,                {1.000f, 1.000f, 1.000f, 1.00f} },
            { ImGuiCol_Border,                 {0.812f, 0.831f, 0.871f, 1.00f} },
            { ImGuiCol_BorderShadow,           {0.000f, 0.000f, 0.000f, 0.00f} },
            { ImGuiCol_FrameBg,                {0.902f, 0.910f, 0.929f, 1.00f} },
            { ImGuiCol_FrameBgHovered,         {0.863f, 0.878f, 0.906f, 1.00f} },
            { ImGuiCol_FrameBgActive,          {0.816f, 0.835f, 0.871f, 1.00f} },
            { ImGuiCol_TitleBg,                {0.945f, 0.949f, 0.961f, 1.00f} },
            { ImGuiCol_TitleBgActive,          {0.914f, 0.922f, 0.937f, 1.00f} },
            { ImGuiCol_TitleBgCollapsed,       {0.945f, 0.949f, 0.961f, 0.85f} },
            { ImGuiCol_MenuBarBg,              {0.945f, 0.949f, 0.961f, 1.00f} },
            { ImGuiCol_ScrollbarBg,            {0.000f, 0.000f, 0.000f, 0.00f} },
            { ImGuiCol_ScrollbarGrab,          {0.769f, 0.784f, 0.824f, 1.00f} },
            { ImGuiCol_ScrollbarGrabHovered,   {0.678f, 0.702f, 0.753f, 1.00f} },
            { ImGuiCol_ScrollbarGrabActive,    {0.576f, 0.604f, 0.667f, 1.00f} },
            { ImGuiCol_CheckMark,              {0.196f, 0.412f, 0.906f, 1.00f} },
            { ImGuiCol_SliderGrab,             {0.196f, 0.412f, 0.906f, 1.00f} },
            { ImGuiCol_SliderGrabActive,       {0.145f, 0.345f, 0.804f, 1.00f} },
            { ImGuiCol_Button,                 {0.906f, 0.914f, 0.933f, 1.00f} },
            { ImGuiCol_ButtonHovered,          {0.851f, 0.863f, 0.894f, 1.00f} },
            { ImGuiCol_ButtonActive,           {0.800f, 0.816f, 0.855f, 1.00f} },
            { ImGuiCol_Header,                 {0.875f, 0.906f, 0.980f, 1.00f} },
            { ImGuiCol_HeaderHovered,          {0.910f, 0.918f, 0.933f, 1.00f} },
            { ImGuiCol_HeaderActive,           {0.812f, 0.867f, 0.976f, 1.00f} },
            { ImGuiCol_Separator,              {0.839f, 0.851f, 0.878f, 1.00f} },
            { ImGuiCol_SeparatorHovered,       {0.196f, 0.412f, 0.906f, 1.00f} },
            { ImGuiCol_SeparatorActive,        {0.145f, 0.345f, 0.804f, 1.00f} },
            { ImGuiCol_ResizeGrip,             {0.650f, 0.670f, 0.720f, 0.25f} },
            { ImGuiCol_ResizeGripHovered,      {0.196f, 0.412f, 0.906f, 0.55f} },
            { ImGuiCol_ResizeGripActive,       {0.145f, 0.345f, 0.804f, 0.85f} },
            { ImGuiCol_Tab,                    {0.870f, 0.885f, 0.920f, 1.00f} },
            { ImGuiCol_TabHovered,             {0.800f, 0.840f, 0.940f, 1.00f} },
            { ImGuiCol_TabSelected,            {0.969f, 0.973f, 0.980f, 1.00f} },
            { ImGuiCol_TextSelectedBg,         {0.196f, 0.412f, 0.906f, 0.25f} },
            { ImGuiCol_NavHighlight,           {0.196f, 0.412f, 0.906f, 0.85f} },
            { ImGuiCol_ModalWindowDimBg,       {0.120f, 0.130f, 0.160f, 0.30f} },
        };
        for (const auto& e : kLightPalette) st.Colors[e.idx] = e.col;
    }
    clear_rgb_[0] = dark ? 0.094f : 0.945f;
    clear_rgb_[1] = dark ? 0.098f : 0.949f;
    clear_rgb_[2] = dark ? 0.114f : 0.961f;
    if (pfn_glClearColor) {
        pfn_glClearColor(clear_rgb_[0], clear_rgb_[1], clear_rgb_[2], 1.0f);
    }
    sync_titlebar_theme(dark);
    return true;
}

void Renderer::shutdown() {
    voxel_gl_.shutdown();
    clear_textures();
    if (imgui_ctx_) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        imgui_ctx_ = nullptr;
    }
    if (gl_) { SDL_GL_DestroyContext(gl_); gl_ = nullptr; }
    if (window_) { SDL_DestroyWindow(window_); window_ = nullptr; }
    SDL_Quit();
}

bool Renderer::poll_events(int wait_ms, bool& had_events, bool& motion_only) {
    had_events = false;
    motion_only = true;
    bool quit = false;
    auto handle = [&](const SDL_Event& e) {
        had_events = true;
        if (e.type != SDL_EVENT_MOUSE_MOTION) motion_only = false;
        ImGui_ImplSDL3_ProcessEvent(&e);
        if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
            quit = true;
        if (e.type == SDL_EVENT_DROP_FILE && on_drop_file && e.drop.data) {
            // SDL3 owns e.drop.data as temporary memory — do NOT SDL_free it.
            on_drop_file(e.drop.data);
        }
        if (e.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED) {
            SDL_DisplayID did = SDL_GetDisplayForWindow(window_);
            float new_scale = (did != 0) ? SDL_GetDisplayContentScale(did) : 1.0f;
            if (new_scale <= 0.0f) new_scale = 1.0f;
            if (new_scale != dpi_scale_) {
                ImGui::GetStyle().ScaleAllSizes(new_scale / dpi_scale_);
                dpi_scale_ = new_scale;
                rebuild_fonts();
            }
        }
    };

    SDL_Event e;
    if (wait_ms > 0) {
        if (SDL_WaitEventTimeout(&e, wait_ms)) {
            handle(e);
            while (SDL_PollEvent(&e)) handle(e);
        }
    } else {
        while (SDL_PollEvent(&e)) handle(e);
    }
    if (!had_events) motion_only = false;
    return !quit;
}

void Renderer::begin_frame() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
}

bool Renderer::is_minimized() const {
    return window_ && (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED) != 0;
}

bool Renderer::want_text_input() const {
    return imgui_ctx_ && ImGui::GetIO().WantTextInput;
}

bool Renderer::any_mouse_down() const {
    return imgui_ctx_ && ImGui::IsAnyMouseDown();
}

bool Renderer::any_item_active() const {
    return imgui_ctx_ && ImGui::IsAnyItemActive();
}

void Renderer::end_frame() {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window_, &w, &h);
    pfn_glViewport(0, 0, w, h);
    pfn_glClear(GL_COLOR_BUFFER_BIT | (depth_bits_ > 0 ? GL_DEPTH_BUFFER_BIT : 0u));
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    SDL_GL_SwapWindow(window_);
    if (!vsync_ok_) {
        Uint64 now = SDL_GetTicks();
        if (last_present_ms_ != 0 && now - last_present_ms_ < 16)
            SDL_Delay((Uint32)(16 - (now - last_present_ms_)));
        last_present_ms_ = SDL_GetTicks();
    }
}

void Renderer::clear_textures() {
    if (pfn_glDeleteTextures) {
        for (auto& kv : tex_cache_) {
            if (kv.second.id) {
                GLuint t = kv.second.id;
                pfn_glDeleteTextures(1, &t);
            }
        }
    }
    tex_cache_.clear();
}

void Renderer::drop_texture(int key) {
    if (!pfn_glDeleteTextures) return;
    auto it = tex_cache_.find(key);
    if (it == tex_cache_.end() || !it->second.id) return;
    GLuint t = it->second.id;
    pfn_glDeleteTextures(1, &t);
    tex_cache_.erase(it);
}

void Renderer::clear_document_textures() {
    voxel_gl_.clear_mesh();
    if (!pfn_glDeleteTextures) { tex_cache_.clear(); return; }
    for (auto it = tex_cache_.begin(); it != tex_cache_.end();) {
        if (it->first >= App::kDocThumbTexKey) {
            GLuint t = it->second.id;
            pfn_glDeleteTextures(1, &t);
            it = tex_cache_.erase(it);
        } else {
            ++it;
        }
    }
}

void* Renderer::texture_by_key(int key) const {
    auto it = tex_cache_.find(key);
    return (it != tex_cache_.end() && it->second.id) ? (void*)(uintptr_t)it->second.id : nullptr;
}

void* Renderer::texture_for(const RgbaImage& img, int key) {
    if (auto it = tex_cache_.find(key); it != tex_cache_.end())
        return (void*)(uintptr_t)it->second.id;
    if (img.pixels.empty()) return nullptr;

    unsigned int tex = 0;
    pfn_glGenTextures(1, &tex);
    tex_cache_[key] = {tex, img.width, img.height};
    pfn_glBindTexture(GL_TEXTURE_2D, tex);
    pfn_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    pfn_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    pfn_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    pfn_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    pfn_glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    pfn_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.width, img.height, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, img.pixels.data());
    return (void*)(uintptr_t)tex;
}

void* Renderer::update_texture(const RgbaImage& img, int key) {
    if (img.pixels.empty() || img.width <= 0 || img.height <= 0) return nullptr;
    auto it = tex_cache_.find(key);
    if (it != tex_cache_.end() && it->second.id != 0) {
        pfn_glBindTexture(GL_TEXTURE_2D, it->second.id);
        pfn_glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        if (it->second.w == img.width && it->second.h == img.height && pfn_glTexSubImage2D) {
            pfn_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, img.width, img.height,
                                GL_RGBA, GL_UNSIGNED_BYTE, img.pixels.data());
        } else {
            pfn_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.width, img.height, 0,
                             GL_RGBA, GL_UNSIGNED_BYTE, img.pixels.data());
            it->second.w = img.width;
            it->second.h = img.height;
        }
        return (void*)(uintptr_t)it->second.id;
    }
    unsigned int tex = 0;
    pfn_glGenTextures(1, &tex);
    tex_cache_[key] = {tex, img.width, img.height};
    pfn_glBindTexture(GL_TEXTURE_2D, tex);
    pfn_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    pfn_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    pfn_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    pfn_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    pfn_glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    pfn_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.width, img.height, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, img.pixels.data());
    return (void*)(uintptr_t)tex;
}

void* Renderer::checker_texture(bool dark) {
    const int key = dark ? kCheckerDarkKey : kCheckerLightKey;
    if (auto it = tex_cache_.find(key); it != tex_cache_.end())
        return (void*)(uintptr_t)it->second.id;

    static constexpr unsigned char kDarkPx[16] = {
        30, 32, 39, 255,   38, 41, 50, 255,
        38, 41, 50, 255,   30, 32, 39, 255,
    };
    static constexpr unsigned char kLightPx[16] = {
        230, 232, 238, 255,  246, 247, 250, 255,
        246, 247, 250, 255,  230, 232, 238, 255,
    };
    unsigned int tex = 0;
    pfn_glGenTextures(1, &tex);
    tex_cache_[key] = {tex, 2, 2};
    pfn_glBindTexture(GL_TEXTURE_2D, tex);
    pfn_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    pfn_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    pfn_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    pfn_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    pfn_glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    pfn_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     dark ? kDarkPx : kLightPx);
    return (void*)(uintptr_t)tex;
}

void Renderer::upload_and_discard(RgbaImage& img, int key) {
    if (!img.empty()) texture_for(img, key);
    img.pixels.clear();
}

void Renderer::upload_document(PxbDocument& doc) {
    for (size_t i = 0; i < doc.frame_images.size(); ++i)
        upload_and_discard(doc.frame_images[i].image, (int)i);
    if (!doc.thumbnail.empty())
        upload_and_discard(doc.thumbnail, App::kDocThumbTexKey);
}

} // namespace pxb
