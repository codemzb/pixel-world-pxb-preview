// ui.cpp - Studio Dear ImGui UI: flush edge-to-edge layout, vector icons,
// checkerboard canvas, floating pills, refined sidebars, custom filmstrip.
// All layout constants are authored at 100% DPI and multiplied by ui_scale().
#include "ui.h"
#include "app.h"
#include "fileutil.h"
#include "i18n.h"
#include "image.h"
#include "regutil.h"
#include "renderer.h"
#include "settings.h"
#include "theme.h"

#include "imgui.h"
#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>

#ifndef IDD_ABOUT
#define IDI_APP           1
#define IDD_ABOUT         100
#define IDC_STATIC_TITLE  1001
#define IDC_STATIC_VER    1002
#define IDC_STATIC_BODY   1003
#define IDC_BTN_WEBSITE   1004
#endif
#endif

namespace pxb {

static constexpr float kListWidth    = 228.0f;
static constexpr float kInfoWidth    = 216.0f;
static constexpr float kFramesHeight = 148.0f;
static constexpr float kStatusHeight = 26.0f;

static float ui_scale() { return ImGui::GetFontSize() / 16.0f; }

// ---- studio color tokens ----------------------------------------------------
struct UiColors {
    ImU32 canvas_bg;
    ImU32 panel_bg;
    ImU32 bar_bg;
    ImU32 divider;
    ImU32 card_bg;
    ImU32 card_hover;
    ImU32 accent;
    ImU32 accent_hover;
    ImU32 accent_tint;
    ImU32 pill_bg;
    ImU32 pill_hover;
    ImU32 pill_border;
    ImU32 pill_text;
    ImU32 text_primary;
    ImU32 text_muted;
    ImU32 badge_bg;
    ImU32 badge_text;
    ImU32 img_frame;
    ImVec4 accent_vec;
    ImVec4 accent_hover_vec;
    ImVec4 text_muted_vec;
    ImVec4 text_primary_vec;
};

static UiColors ui_colors(bool dark) {
    UiColors c;
    if (dark) {
        c.canvas_bg    = IM_COL32(21, 22, 26, 255);     // #15161A
        c.panel_bg     = IM_COL32(28, 30, 34, 255);     // #1C1E22
        c.bar_bg       = IM_COL32(24, 25, 29, 255);     // #18191D
        c.divider      = IM_COL32(46, 48, 56, 255);     // #2E3038
        c.card_bg      = IM_COL32(36, 39, 46, 255);     // #24272E
        c.card_hover   = IM_COL32(44, 48, 57, 255);     // #2C3039
        c.accent       = IM_COL32(82, 130, 245, 255);   // #5282F5
        c.accent_hover = IM_COL32(107, 150, 250, 255);  // #6B96FA
        c.accent_tint  = IM_COL32(82, 130, 245, 44);
        c.pill_bg      = IM_COL32(20, 22, 27, 222);
        c.pill_hover   = IM_COL32(52, 58, 72, 236);
        c.pill_border  = IM_COL32(255, 255, 255, 36);
        c.pill_text    = IM_COL32(242, 244, 248, 255);
        c.text_primary = IM_COL32(236, 238, 244, 255);  // #ECEEF4
        c.text_muted   = IM_COL32(138, 144, 160, 255);  // #8A90A0
        c.img_frame    = IM_COL32(255, 255, 255, 36);
        c.accent_vec       = ImVec4(0.322f, 0.510f, 0.961f, 1.0f);
        c.accent_hover_vec = ImVec4(0.420f, 0.588f, 0.980f, 1.0f);
        c.text_muted_vec   = ImVec4(0.541f, 0.565f, 0.627f, 1.0f);
        c.text_primary_vec = ImVec4(0.925f, 0.933f, 0.957f, 1.0f);
    } else {
        c.canvas_bg    = IM_COL32(234, 236, 239, 255);  // #EAECEF
        c.panel_bg     = IM_COL32(247, 248, 250, 255);  // #F7F8FA
        c.bar_bg       = IM_COL32(241, 242, 245, 255);  // #F1F2F5
        c.divider      = IM_COL32(214, 217, 224, 255);  // #D6D9E0
        c.card_bg      = IM_COL32(236, 238, 242, 255);  // #ECEEF2
        c.card_hover   = IM_COL32(228, 231, 238, 255);  // #E4E7EE
        c.accent       = IM_COL32(50, 105, 231, 255);   // #3269E7
        c.accent_hover = IM_COL32(37, 88, 205, 255);    // #2558CD
        c.accent_tint  = IM_COL32(50, 105, 231, 28);
        c.pill_bg      = IM_COL32(255, 255, 255, 238);
        c.pill_hover   = IM_COL32(228, 233, 244, 248);
        c.pill_border  = IM_COL32(28, 31, 38, 36);
        c.pill_text    = IM_COL32(28, 31, 38, 255);
        c.text_primary = IM_COL32(28, 31, 38, 255);     // #1C1F26
        c.text_muted   = IM_COL32(104, 112, 128, 255);  // #687080
        c.img_frame    = IM_COL32(28, 31, 38, 42);
        c.accent_vec       = ImVec4(0.196f, 0.412f, 0.906f, 1.0f);
        c.accent_hover_vec = ImVec4(0.145f, 0.345f, 0.804f, 1.0f);
        c.text_muted_vec   = ImVec4(0.408f, 0.439f, 0.502f, 1.0f);
        c.text_primary_vec = ImVec4(0.110f, 0.122f, 0.149f, 1.0f);
    }
    c.badge_bg   = IM_COL32(18, 20, 25, 196);
    c.badge_text = IM_COL32(244, 246, 250, 255);
    return c;
}

static void draw_checker(ImDrawList* dl, Renderer& renderer, bool dark,
                         const ImVec2& p0, const ImVec2& p1, float tile_px) {
    if (p1.x <= p0.x || p1.y <= p0.y || tile_px <= 0.0f) return;
    const float period = tile_px * 2.0f;
    dl->AddImage(renderer.checker_texture(dark), p0, p1,
                 ImVec2(0.0f, 0.0f),
                 ImVec2((p1.x - p0.x) / period, (p1.y - p0.y) / period));
}

static std::string to_lower_ascii(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

static void clamp_pan(float& pan, float disp, float avail) {
    pan = (disp > avail) ? std::clamp(pan, avail - disp, 0.0f) : 0.0f;
}

static float image_origin(float disp, float avail, float pan) {
    return (disp <= avail) ? (avail - disp) * 0.5f : pan;
}

static std::string format_iso_short(const std::string& iso) {
    // "2026-07-13T17:19:24.464Z" -> "2026-07-13 17:19"
    if (iso.size() >= 16 && iso[4] == '-' && iso[7] == '-' &&
        (iso[10] == 'T' || iso[10] == 't') && iso[13] == ':') {
        return iso.substr(0, 10) + " " + iso.substr(11, 5);
    }
    return iso;
}

// ---- About: native Win32 dialog (avoid ImGui popups on menu close) ---------
#ifdef _WIN32
static std::wstring u8w(const char* s) {
    return s ? utf8_to_wide(s) : std::wstring();
}

static INT_PTR CALLBACK about_dlg_proc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM) {
    switch (msg) {
    case WM_INITDIALOG: {
        if (HICON icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP))) {
            SendMessageW(hDlg, WM_SETICON, ICON_SMALL, (LPARAM)icon);
            SendMessageW(hDlg, WM_SETICON, ICON_BIG, (LPARAM)icon);
        }
        char line[256];
        snprintf(line, sizeof(line), tr(Str::AboutVersionFmt), kAppVersion);
        std::wstring ver = u8w(line);
        snprintf(line, sizeof(line), tr(Str::AboutBuildFmt), __DATE__);
        std::wstring build = u8w(line);
        std::wstring body = u8w(tr(Str::AboutPowered)) + L"\n" + build +
                            L"\n\n" + u8w(kHomepage) + L"\n" + u8w(kAppCopyright) +
                            L"\n" + u8w(kAppAuthor) + L" · " + u8w(tr(Str::LicenseValue));

        SetWindowTextW(hDlg, u8w(tr(Str::AboutTitle)).c_str());
        SetDlgItemTextW(hDlg, IDC_STATIC_TITLE, u8w(kAppName).c_str());
        SetDlgItemTextW(hDlg, IDC_STATIC_VER, ver.c_str());
        SetDlgItemTextW(hDlg, IDC_STATIC_BODY, body.c_str());
        SetDlgItemTextW(hDlg, IDC_BTN_WEBSITE, u8w(tr(Str::AboutOpenHomepage)).c_str());
        SetDlgItemTextW(hDlg, IDOK, u8w(tr(Str::AboutClose)).c_str());
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == IDC_BTN_WEBSITE) {
            ShellExecuteW(nullptr, L"open", u8w(kHomepage).c_str(), nullptr,
                          nullptr, SW_SHOWNORMAL);
            return TRUE;
        }
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL) {
            EndDialog(hDlg, LOWORD(wParam));
            return TRUE;
        }
        break;
    }
    return FALSE;
}

static void show_about_dialog(void* sdl_window) {
    HWND parent = nullptr;
    if (sdl_window) {
        parent = (HWND)SDL_GetPointerProperty(
            SDL_GetWindowProperties((SDL_Window*)sdl_window),
            SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
    }
    DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_ABOUT),
                    parent, about_dlg_proc, 0);
}

static void run_association(bool do_register) {
    std::string err;
    const bool ok = do_register ? register_pxb_association(err)
                                : unregister_pxb_association(err);
    const char* title = do_register ? tr(Str::AssocRegisterTitle)
                                    : tr(Str::AssocUnregisterTitle);
    if (ok) {
        const char* msg = !err.empty() ? err.c_str()
                                       : tr(do_register ? Str::AssocRegisterOk
                                                        : Str::AssocUnregisterOk);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, title, msg, nullptr);
    } else {
        std::string msg = std::string(tr(Str::AssocFailPrefix)) + err;
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, msg.c_str(), nullptr);
    }
}
#else
static const RgbaImage& about_icon_image() {
    static RgbaImage img;
    static bool loaded = false;
    if (loaded) return img;
    loaded = true;
    std::string d = exe_dir();
    if (!d.empty()) img = load_png_file(path_join(d, "icon.png"));
    if (img.empty()) img = load_png_file("icon.png");
    if (!img.empty()) img = fit_square_nearest(img, 128);
    return img;
}
#endif // _WIN32

static std::string open_file_dialog() {
#ifdef _WIN32
    wchar_t file[MAX_PATH] = {0};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    // Win32 filter is double-NUL-terminated; append L'\0' explicitly (embedded
    // NULs in string literals truncate at compile time).
    std::wstring filter;
    filter += trw(Str::DlgPxbFiles); filter += L'\0';
    filter += L"*.pxb";              filter += L'\0';
    filter += trw(Str::DlgAllFiles); filter += L'\0';
    filter += L"*.*";                filter += L'\0';
    filter += L'\0';
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    return GetOpenFileNameW(&ofn) ? wide_to_utf8(file) : std::string();
#else
    return {};
#endif
}

// ---- vector icon helpers (crisp at every DPI) -------------------------------
static bool icon_toggle_button(const char* id, bool active, const UiColors& c,
                               float w, float h, int kind, const char* tooltip) {
    const float s = ui_scale();
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered();
    if (hov) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (tooltip) ImGui::SetTooltip("%s", tooltip);
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 mn = ImGui::GetItemRectMin();
    const ImVec2 mx = ImGui::GetItemRectMax();
    if (active || hov) {
        dl->AddRectFilled(mn, mx, active ? c.accent_tint : c.card_hover, 5.0f * s);
    }
    const ImU32 stroke = active ? c.accent : (hov ? c.text_primary : c.text_muted);
    const float cx = (mn.x + mx.x) * 0.5f;
    const float cy = (mn.y + mx.y) * 0.5f;
    const float bw = 14.0f * s, bh = 11.0f * s;
    const ImVec2 r0(cx - bw * 0.5f, cy - bh * 0.5f);
    const ImVec2 r1(cx + bw * 0.5f, cy + bh * 0.5f);
    const float t = std::max(1.0f, 1.3f * s);
    dl->AddRect(r0, r1, stroke, 2.0f * s, 0, t);
    if (kind == 0) {        // left sidebar
        const float x = r0.x + bw * 0.34f;
        if (active) dl->AddRectFilled(ImVec2(r0.x + 1.0f, r0.y + 1.0f),
                                      ImVec2(x, r1.y - 1.0f), c.accent_tint);
        dl->AddLine(ImVec2(x, r0.y), ImVec2(x, r1.y), stroke, t);
    } else if (kind == 1) { // right sidebar
        const float x = r1.x - bw * 0.34f;
        if (active) dl->AddRectFilled(ImVec2(x, r0.y + 1.0f),
                                      ImVec2(r1.x - 1.0f, r1.y - 1.0f), c.accent_tint);
        dl->AddLine(ImVec2(x, r0.y), ImVec2(x, r1.y), stroke, t);
    } else {                // minimap corner pip
        const ImVec2 p0(r1.x - 5.5f * s, r1.y - 4.5f * s);
        const ImVec2 p1(r1.x - 2.0f * s, r1.y - 2.0f * s);
        dl->AddRectFilled(p0, p1, stroke, 1.0f * s);
    }
    return clicked;
}

static bool transport_icon_btn(const char* id, float w, float h, int kind,
                               bool disabled, const UiColors& c) {
    const float s = ui_scale();
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool hov = !disabled && ImGui::IsItemHovered();
    const bool act = !disabled && ImGui::IsItemActive();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    const ImU32 bg = act ? c.divider : (hov ? c.card_hover : c.card_bg);
    dl->AddRectFilled(mn, mx, bg, 5.0f * s);
    const ImU32 fg = disabled ? c.divider : (hov ? c.text_primary : c.text_muted);

    const float cx = (mn.x + mx.x) * 0.5f;
    const float cy = (mn.y + mx.y) * 0.5f;
    const float r = 4.2f * s;
    const float bw = std::max(1.5f, 1.7f * s);
    switch (kind) {
    case 0: // stop
        dl->AddRectFilled(ImVec2(cx - r * 0.85f, cy - r * 0.85f),
                          ImVec2(cx + r * 0.85f, cy + r * 0.85f), fg, 1.0f * s);
        break;
    case 1: // first |<
        dl->AddRectFilled(ImVec2(cx - r - 1.0f * s, cy - r),
                          ImVec2(cx - r + bw - 1.0f * s, cy + r), fg);
        dl->AddTriangleFilled(ImVec2(cx - r + bw + 0.5f * s, cy),
                              ImVec2(cx + r, cy - r),
                              ImVec2(cx + r, cy + r), fg);
        break;
    case 2: // prev <
        dl->AddTriangleFilled(ImVec2(cx - r * 0.85f, cy),
                              ImVec2(cx + r * 0.75f, cy - r),
                              ImVec2(cx + r * 0.75f, cy + r), fg);
        break;
    case 3: // next >
        dl->AddTriangleFilled(ImVec2(cx + r * 0.85f, cy),
                              ImVec2(cx - r * 0.75f, cy - r),
                              ImVec2(cx - r * 0.75f, cy + r), fg);
        break;
    case 4: // last >|
        dl->AddRectFilled(ImVec2(cx + r - bw + 1.0f * s, cy - r),
                          ImVec2(cx + r + 1.0f * s, cy + r), fg);
        dl->AddTriangleFilled(ImVec2(cx + r - bw - 0.5f * s, cy),
                              ImVec2(cx - r, cy - r),
                              ImVec2(cx - r, cy + r), fg);
        break;
    }
    return clicked && !disabled;
}

// ---- sibling list helpers ---------------------------------------------------
static const std::vector<size_t>& filtered_siblings(const App& app) {
    static uint64_t s_ver = UINT64_MAX;
    static std::string s_filter;
    static std::vector<size_t> s_filtered;
    const uint64_t ver = app.siblings_version();
    if (ver == s_ver && s_filter == app.sibling_filter) return s_filtered;
    s_ver = ver;
    s_filter = app.sibling_filter;
    s_filtered.clear();
    const auto& sibs = app.sibling_pxb();
    const std::string filter = to_lower_ascii(s_filter);
    for (size_t i = 0; i < sibs.size(); ++i) {
        if (!filter.empty() &&
            to_lower_ascii(path_filename(sibs[i])).find(filter) == std::string::npos)
            continue;
        s_filtered.push_back(i);
    }
    return s_filtered;
}

struct RowCache {
    std::string disp_name;
    float name_w = -1.0f;
    float name_lh = -1.0f;
    std::string meta_str;
    uint64_t size = 0;
    int64_t mtime_ns = 0;
    bool has_meta = false;
};

static int wrapped_lines(const std::string& t, float wrap_w, float line_h) {
    if (t.empty()) return 1;
    ImVec2 sz = ImGui::CalcTextSize(t.c_str(), nullptr, false, wrap_w);
    return std::max(1, (int)ceilf(sz.y / line_h - 0.01f));
}

static std::string clamp_wrapped(const std::string& name, float wrap_w,
                                 float line_h, int max_lines) {
    if (wrapped_lines(name, wrap_w, line_h) <= max_lines) return name;
    std::vector<size_t> cuts = {0};
    for (size_t i = 0; i < name.size();) {
        unsigned char c = (unsigned char)name[i];
        i += (c < 0x80) ? 1 : ((c & 0xE0) == 0xC0) ? 2 : ((c & 0xF0) == 0xE0) ? 3 : 4;
        cuts.push_back(std::min(i, name.size()));
    }
    static const std::string kEll = "\xE2\x80\xA6";
    size_t lo = 0, hi = cuts.size() - 1;
    while (lo < hi) {
        size_t mid = (lo + hi + 1) / 2;
        if (wrapped_lines(name.substr(0, cuts[mid]) + kEll, wrap_w, line_h) <= max_lines)
            lo = mid;
        else
            hi = mid - 1;
    }
    return name.substr(0, cuts[lo]) + kEll;
}

static std::string format_bytes(uint64_t b) {
    char buf[32];
    if (b < 1024)
        snprintf(buf, sizeof buf, "%llu B", (unsigned long long)b);
    else if (b < 1024ull * 1024)
        snprintf(buf, sizeof buf, "%.1f KB", (double)b / 1024.0);
    else if (b < 1024ull * 1024 * 1024)
        snprintf(buf, sizeof buf, "%.1f MB", (double)b / (1024.0 * 1024.0));
    else
        snprintf(buf, sizeof buf, "%.2f GB", (double)b / (1024.0 * 1024.0 * 1024.0));
    return buf;
}

static std::string format_mtime(int64_t unix_sec) {
    time_t t = (time_t)unix_sec;
    struct tm tm_buf;
#ifdef _WIN32
    if (localtime_s(&tm_buf, &t) != 0) return {};
#else
    if (!localtime_r(&t, &tm_buf)) return {};
#endif
    char buf[32];
    strftime(buf, sizeof buf, "%Y-%m-%d %H:%M", &tm_buf);
    return buf;
}

static void navigate_siblings(App& app, int dir) {
    const auto& fl = filtered_siblings(app);
    if (fl.empty()) return;
    size_t idx = (dir > 0) ? fl.size() - 1 : 0;
    bool found = false;
    const std::string cur_name = path_filename(app.current_path);
    for (size_t i = 0; i < fl.size(); ++i) {
        if (path_filename(app.sibling_pxb()[fl[i]]) == cur_name) {
            idx = i;
            found = true;
            break;
        }
    }
    if (found) idx = (idx + dir + fl.size()) % fl.size();
    const std::string p = app.sibling_pxb()[fl[idx]];
    if (path_filename(p) != cur_name) app.load_file(p);
}

// ---- preview & minimap ------------------------------------------------------
static const RgbaImage* pick_display_image(App& app, Renderer& renderer,
                                             int* key, float* comp_scale) {
    *key = App::kDocThumbTexKey;
    *comp_scale = 1.0f;
    if (app.doc.v14) {
        return app.v14_active_frame(renderer, key);
    }
    if (const RgbaImage* comp = app.layer_composite_if_filtering()) {
        *key = App::kLayerCompositeTexKey;
        *comp_scale = app.layer_composite_scale();
        return comp;
    }
    if (!app.doc.frame_images.empty() && app.current_frame < app.frame_count()) {
        *key = app.current_frame;
        return &app.doc.frame_images[app.current_frame].image;
    }
    return !app.doc.thumbnail.empty() ? &app.doc.thumbnail : nullptr;
}

static void draw_minimap(App& app, Renderer& renderer, bool dark, const UiColors& c,
                         const RgbaImage& img, int tex_key, const ImVec2& avail,
                         const ImVec2& pos, const ImVec2& disp, float zeff) {
    const float sc = ui_scale();
    const float map_w = 128.0f * sc, map_h = 90.0f * sc, pad = 6.0f * sc;
    const float head_h = ImGui::GetTextLineHeight() * 0.85f + 4.0f * sc;
    const float total_w = map_w + pad * 2.0f;
    const float total_h = pad + head_h + 4.0f * sc + map_h + pad;
    if (avail.x < total_w + 16.0f * sc || avail.y < total_h + 16.0f * sc) return;

    const float m = 12.0f * sc;
    auto clamp_off = [m](float v, float total, float space) {
        return std::clamp(v, m, std::max(m, space - total - m));
    };
    if (app.minimap_off_x <= 0.0f) app.minimap_off_x = m;
    if (app.minimap_off_y <= 0.0f) app.minimap_off_y = m;
    app.minimap_off_x = clamp_off(app.minimap_off_x, total_w, avail.x);
    app.minimap_off_y = clamp_off(app.minimap_off_y, total_h, avail.y);

    ImGui::SetCursorPos(ImVec2(avail.x - total_w - app.minimap_off_x,
                               avail.y - total_h - app.minimap_off_y));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::ColorConvertU32ToFloat4(c.pill_bg));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(c.pill_border));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f * sc);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("##minimap", ImVec2(total_w, total_h), true,
                      ImGuiWindowFlags_NoScrollbar |
                      ImGuiWindowFlags_NoScrollWithMouse |
                      ImGuiWindowFlags_NoSavedSettings);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::SetCursorPos(ImVec2(pad, pad * 0.6f));
    ImGui::InvisibleButton("##mm_drag", ImVec2(map_w, head_h));
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    if (ImGui::IsItemActive()) {
        app.minimap_off_x = clamp_off(app.minimap_off_x - ImGui::GetIO().MouseDelta.x, total_w, avail.x);
        app.minimap_off_y = clamp_off(app.minimap_off_y - ImGui::GetIO().MouseDelta.y, total_h, avail.y);
    }
    const ImVec2 dm = ImGui::GetItemRectMin();
    const float meta_fs = ImGui::GetFontSize() * 0.80f;
    // 2x3 drag grip dots on the left of the header.
    const float dot_r = std::max(1.0f, 1.1f * sc);
    for (int r = 0; r < 2; ++r) {
        for (int col = 0; col < 3; ++col) {
            dl->AddCircleFilled(ImVec2(dm.x + 2.0f * sc + col * 3.5f * sc,
                                       dm.y + head_h * 0.5f + (r - 0.5f) * 3.5f * sc),
                                dot_r, c.text_muted);
        }
    }
    dl->AddText(ImGui::GetFont(), meta_fs,
                ImVec2(dm.x + 15.0f * sc, dm.y + (head_h - meta_fs) * 0.5f),
                c.text_muted, tr(Str::PanelMinimap));

    const float k = std::min(map_w / (float)img.width, map_h / (float)img.height);
    const ImVec2 msz((float)img.width * k, (float)img.height * k);
    const ImVec2 map_pos(pad + (map_w - msz.x) * 0.5f,
                         pad + head_h + 2.0f * sc + (map_h - msz.y) * 0.5f);
    ImGui::SetCursorPos(map_pos);
    ImGui::InvisibleButton("##mm_area", msz);
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    const ImVec2 imn = ImGui::GetItemRectMin();
    const ImVec2 map_end(imn.x + msz.x, imn.y + msz.y);
    draw_checker(dl, renderer, dark, imn, map_end, 5.0f * sc);
    dl->AddImage(renderer.texture_for(img, tex_key), imn, map_end);
    dl->AddRect(imn, map_end, c.img_frame, 0.0f, 0, 1.0f);

    const ImVec2 r0(std::clamp(imn.x + (-pos.x / zeff) * k, imn.x, map_end.x),
                    std::clamp(imn.y + (-pos.y / zeff) * k, imn.y, map_end.y));
    const ImVec2 r1(std::clamp(imn.x + ((avail.x - pos.x) / zeff) * k, imn.x, map_end.x),
                    std::clamp(imn.y + ((avail.y - pos.y) / zeff) * k, imn.y, map_end.y));
    if (r1.x > r0.x && r1.y > r0.y) {
        const ImU32 dim = IM_COL32(0, 0, 0, 128);
        if (r0.x > imn.x)     dl->AddRectFilled(imn, ImVec2(r0.x, map_end.y), dim);
        if (r1.x < map_end.x) dl->AddRectFilled(ImVec2(r1.x, imn.y), map_end, dim);
        if (r0.y > imn.y)     dl->AddRectFilled(ImVec2(r0.x, imn.y), ImVec2(r1.x, r0.y), dim);
        if (r1.y < map_end.y) dl->AddRectFilled(ImVec2(r0.x, r1.y), ImVec2(r1.x, map_end.y), dim);
        dl->AddRect(ImVec2(r0.x - 1.0f, r0.y - 1.0f), ImVec2(r1.x + 1.0f, r1.y + 1.0f),
                    IM_COL32(0, 0, 0, 140), 2.0f * sc, 0, 1.5f * sc);
        dl->AddRect(r0, r1, c.accent, 2.0f * sc, 0, 2.0f * sc);
    }

    static ImVec2 s_grab_off;
    if (ImGui::IsItemActivated()) {
        const ImVec2 mid((r0.x + r1.x) * 0.5f, (r0.y + r1.y) * 0.5f);
        const ImVec2 mp = ImGui::GetIO().MousePos;
        const bool over_box = mp.x >= r0.x && mp.x <= r1.x && mp.y >= r0.y && mp.y <= r1.y;
        s_grab_off = over_box ? ImVec2(mp.x - mid.x, mp.y - mid.y) : ImVec2(0.0f, 0.0f);
    }
    if (ImGui::IsItemActive()) {
        const ImVec2 mid(ImGui::GetIO().MousePos.x - s_grab_off.x,
                         ImGui::GetIO().MousePos.y - s_grab_off.y);
        app.pan_x = avail.x * 0.5f - ((mid.x - imn.x) / k) * zeff;
        app.pan_y = avail.y * 0.5f - ((mid.y - imn.y) / k) * zeff;
        clamp_pan(app.pan_x, disp.x, avail.x);
        clamp_pan(app.pan_y, disp.y, avail.y);
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

static float panel_splitter(const char* id, float height, const UiColors& c) {
    const float sc = ui_scale();
    const float w = 5.0f * sc;
    ImGui::SameLine(0.0f, 0.0f);
    const ImVec2 line_pos = ImGui::GetCursorPos();
    ImGui::InvisibleButton(id, ImVec2(w, height));
    const bool hov = ImGui::IsItemHovered();
    const bool act = ImGui::IsItemActive();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    const float cx = floorf((mn.x + mx.x) * 0.5f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(mn, mx, c.panel_bg);
    if (act || hov) {
        dl->AddRectFilled(ImVec2(cx - 1.0f, mn.y), ImVec2(cx + 1.0f, mx.y), c.accent);
    } else {
        dl->AddLine(ImVec2(cx, mn.y), ImVec2(cx, mx.y), c.divider, 1.0f);
    }
    // Reset cursor to row top so the following child isn't pushed below clip rect.
    ImGui::SetCursorPos(ImVec2(line_pos.x + w, line_pos.y));
    return act ? ImGui::GetIO().MouseDelta.x : 0.0f;
}

// ---- spatial 2.5D/3D viewport -----------------------------------------------
struct VoxelDrawState {
    Renderer* renderer = nullptr;
    VoxelCamera cam;
    ImVec2 origin;
    ImVec2 size;
    bool dark = true;
};

static VoxelDrawState g_voxel_draw_state;

static void voxel_draw_callback(const ImDrawList*, const ImDrawCmd* cmd) {
    const auto* st = static_cast<const VoxelDrawState*>(cmd->UserCallbackData);
    if (!st || !st->renderer || !st->renderer->has_voxel_gl()) return;
    ImDrawData* dd = ImGui::GetDrawData();
    if (!dd) return;
    const float fb_w = dd->DisplaySize.x * dd->FramebufferScale.x;
    const float fb_h = dd->DisplaySize.y * dd->FramebufferScale.y;
    if (fb_w <= 0.0f || fb_h <= 0.0f) return;

    const float ox = (st->origin.x - dd->DisplayPos.x) * dd->FramebufferScale.x;
    const float oy = (st->origin.y - dd->DisplayPos.y) * dd->FramebufferScale.y;
    const float ow = st->size.x * dd->FramebufferScale.x;
    const float oh = st->size.y * dd->FramebufferScale.y;
    const int vp_x = (int)lroundf(ox);
    const int vp_y = (int)lroundf(fb_h - (oy + oh));
    const int vp_w = std::max(0, (int)lroundf(ow));
    const int vp_h = std::max(0, (int)lroundf(oh));

    const float cmin_x = std::max(ox, (cmd->ClipRect.x - dd->DisplayPos.x) * dd->FramebufferScale.x);
    const float cmin_y = std::max(oy, (cmd->ClipRect.y - dd->DisplayPos.y) * dd->FramebufferScale.y);
    const float cmax_x = std::min(ox + ow, (cmd->ClipRect.z - dd->DisplayPos.x) * dd->FramebufferScale.x);
    const float cmax_y = std::min(oy + oh, (cmd->ClipRect.w - dd->DisplayPos.y) * dd->FramebufferScale.y);
    if (cmax_x <= cmin_x || cmax_y <= cmin_y) return;

    const int sc_x = (int)floorf(cmin_x);
    const int sc_y = (int)floorf(fb_h - cmax_y);
    const int sc_w = std::max(0, (int)ceilf(cmax_x - cmin_x));
    const int sc_h = std::max(0, (int)ceilf(cmax_y - cmin_y));
    st->renderer->voxel_gl().draw(st->cam, vp_x, vp_y, vp_w, vp_h,
                                  sc_x, sc_y, sc_w, sc_h, st->dark);
}

static std::string format_voxel_count(size_t n) {
    char buf[32];
    if (n >= 1000000u)
        snprintf(buf, sizeof(buf), "%.2fM", (double)n / 1000000.0);
    else if (n >= 1000u)
        snprintf(buf, sizeof(buf), "%.1fK", (double)n / 1000.0);
    else
        snprintf(buf, sizeof(buf), "%zu", n);
    return buf;
}

struct PillSeg {
    const char* id;
    const char* label;
    bool active;
};

static int draw_segmented_pill(ImDrawList* dl, const ImVec2& anchor_right_y,
                               const PillSeg* segs, int count,
                               const UiColors& c, float sc, bool bottom_align) {
    const float fs = ImGui::GetFontSize() * 0.84f;
    const float seg_h = 26.0f * sc;
    const float pad_x = 9.0f * sc;
    float widths[8] = {};
    float total_w = 0.0f;
    for (int i = 0; i < count && i < 8; ++i) {
        const ImVec2 tsz = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, segs[i].label);
        widths[i] = tsz.x + pad_x * 2.0f;
        total_w += widths[i];
    }
    const ImVec2 b0(anchor_right_y.x - total_w,
                    bottom_align ? (anchor_right_y.y - seg_h) : anchor_right_y.y);
    const ImVec2 b1(anchor_right_y.x, b0.y + seg_h);
    dl->AddRectFilled(b0, b1, c.pill_bg, 7.0f * sc);

    int clicked_idx = -1;
    float cur_x = b0.x;
    for (int i = 0; i < count && i < 8; ++i) {
        const ImVec2 s0(cur_x, b0.y);
        const ImVec2 s1(cur_x + widths[i], b1.y);
        ImGui::SetCursorScreenPos(s0);
        const bool clicked = ImGui::InvisibleButton(segs[i].id, ImVec2(widths[i], seg_h));
        const bool hov = ImGui::IsItemHovered();
        const ImDrawFlags rflags = (count == 1) ? ImDrawFlags_RoundCornersAll
                                 : (i == 0) ? ImDrawFlags_RoundCornersLeft
                                 : (i == count - 1) ? ImDrawFlags_RoundCornersRight
                                                    : ImDrawFlags_RoundCornersNone;
        if (segs[i].active)
            dl->AddRectFilled(s0, s1, c.accent_tint, 7.0f * sc, rflags);
        if (hov) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            dl->AddRectFilled(s0, s1, c.pill_hover, 7.0f * sc, rflags);
        }
        if (i > 0) {
            dl->AddLine(ImVec2(s0.x, b0.y + 5.0f * sc), ImVec2(s0.x, b1.y - 5.0f * sc),
                        c.pill_border, 1.0f);
        }
        const ImVec2 tsz = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, segs[i].label);
        dl->AddText(ImGui::GetFont(), fs,
                    ImVec2((s0.x + s1.x - tsz.x) * 0.5f, (s0.y + s1.y - tsz.y) * 0.5f),
                    segs[i].active ? c.accent : c.pill_text, segs[i].label);
        if (clicked) clicked_idx = i;
        cur_x += widths[i];
    }
    dl->AddRect(b0, b1, c.pill_border, 7.0f * sc, 0, 1.0f);
    return clicked_idx;
}

static void draw_view_mode_pill(App& app, ImDrawList* dl,
                                const ImVec2& origin, const ImVec2& avail,
                                float left_end_x, float right_start_x,
                                const UiColors& c, float sc) {
    const float fs = ImGui::GetFontSize() * 0.84f;
    const float pad_x = 9.0f * sc;
    const PillSeg segs[3] = {
        { "##vm_2d",  tr(Str::Mode2D),  app.view_mode == ViewMode::Mode2D },
        { "##vm_25d", tr(Str::Mode25D), app.view_mode == ViewMode::Mode25D },
        { "##vm_3d",  tr(Str::Mode3D),  app.view_mode == ViewMode::Mode3D },
    };
    float total_w = 0.0f;
    for (int i = 0; i < 3; ++i)
        total_w += ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, segs[i].label).x + pad_x * 2.0f;

    const float gap = 8.0f * sc;
    const float center_left = origin.x + (avail.x - total_w) * 0.5f;
    const bool fits_top = (center_left >= left_end_x + gap) &&
                          (center_left + total_w <= right_start_x - gap);
    const ImVec2 anchor = fits_top
        ? ImVec2(center_left + total_w, origin.y + 12.0f * sc)
        : ImVec2(origin.x + 12.0f * sc + total_w, origin.y + 44.0f * sc);

    const int hit = draw_segmented_pill(dl, anchor, segs, 3, c, sc, false);
    if (hit == 0)      app.set_view_mode(ViewMode::Mode2D);
    else if (hit == 1) app.set_view_mode(ViewMode::Mode25D);
    else if (hit == 2) app.set_view_mode(ViewMode::Mode3D);
}

static void draw_voxel_view(App& app, Renderer& renderer, bool dark, const UiColors& c,
                            const ImVec2& origin, const ImVec2& avail) {
    const float sc = ui_scale();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    app.ensure_voxel_mesh(renderer);
    const VoxelScene* vs = app.active_voxel_scene();
    if (!vs) return;

    const bool use_gl = renderer.has_voxel_gl();
    dl->ChannelsSplit(2);
    dl->ChannelsSetCurrent(1);

    // Top-left info pill: [2D/2.5D/3D | 306.1K | 1 / 2]
    float left_end_x = origin.x + 12.0f * sc;
    {
        const char* dim_txt = (app.view_mode == ViewMode::Mode2D)  ? "2D"
                            : (app.view_mode == ViewMode::Mode25D) ? "2.5D" : "3D";
        const std::string vox_txt = format_voxel_count(app.voxel_visible_count());
        char frame_txt[32] = "";
        const bool multi = app.frame_count() > 1;
        if (multi)
            snprintf(frame_txt, sizeof(frame_txt), "%d / %d",
                     app.current_frame + 1, app.frame_count());
        const float fs = ImGui::GetFontSize() * 0.86f;
        const ImVec2 dsz = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, dim_txt);
        const ImVec2 vsz = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, vox_txt.c_str());
        const ImVec2 fsz = multi ? ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, frame_txt)
                                 : ImVec2(0, 0);
        const float px = 10.0f * sc, ph = 26.0f * sc, sep = 15.0f * sc;
        const float pw = px * 2.0f + dsz.x + sep + vsz.x + (multi ? sep + fsz.x : 0.0f);
        const ImVec2 p0(origin.x + 12.0f * sc, origin.y + 12.0f * sc);
        const ImVec2 p1(p0.x + pw, p0.y + ph);
        dl->AddRectFilled(p0, p1, c.pill_bg, 7.0f * sc);
        dl->AddRect(p0, p1, c.pill_border, 7.0f * sc, 0, 1.0f);
        float tx = p0.x + px;
        dl->AddText(ImGui::GetFont(), fs, ImVec2(tx, p0.y + (ph - dsz.y) * 0.5f), c.accent, dim_txt);
        tx += dsz.x;
        dl->AddLine(ImVec2(tx + sep * 0.5f, p0.y + 6.0f * sc),
                    ImVec2(tx + sep * 0.5f, p1.y - 6.0f * sc), c.pill_border, 1.0f);
        tx += sep;
        dl->AddText(ImGui::GetFont(), fs, ImVec2(tx, p0.y + (ph - vsz.y) * 0.5f),
                    c.pill_text, vox_txt.c_str());
        if (multi) {
            tx += vsz.x;
            dl->AddLine(ImVec2(tx + sep * 0.5f, p0.y + 6.0f * sc),
                        ImVec2(tx + sep * 0.5f, p1.y - 6.0f * sc), c.pill_border, 1.0f);
            tx += sep;
            dl->AddText(ImGui::GetFont(), fs, ImVec2(tx, p0.y + (ph - fsz.y) * 0.5f),
                        c.pill_text, frame_txt);
        }
        left_end_x = p1.x;
    }

    // Top-right view preset pill (5 face presets in 2D, 6 incl. Iso in 2.5D/3D).
    float right_start_x = origin.x + avail.x - 12.0f * sc;
    {
        const float fs = ImGui::GetFontSize() * 0.84f;
        const float pad_x = 9.0f * sc;
        if (app.view_mode == ViewMode::Mode2D) {
            const PillSeg presets[5] = {
                { "##vp_front", tr(Str::ViewFront), false },
                { "##vp_back",  tr(Str::ViewBack),  false },
                { "##vp_left",  tr(Str::ViewLeft),  false },
                { "##vp_right", tr(Str::ViewRight), false },
                { "##vp_top",   tr(Str::ViewTop),   false },
            };
            float tw = 0.0f;
            for (int i = 0; i < 5; ++i)
                tw += ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, presets[i].label).x + pad_x * 2.0f;
            right_start_x = origin.x + avail.x - 12.0f * sc - tw;
            const int hit = draw_segmented_pill(
                dl, ImVec2(origin.x + avail.x - 12.0f * sc, origin.y + 12.0f * sc),
                presets, 5, c, sc, false);
            if (hit >= 0) {
                static constexpr VoxelViewPreset kOrder[5] = {
                    VoxelViewPreset::Front, VoxelViewPreset::Back,
                    VoxelViewPreset::Left, VoxelViewPreset::Right, VoxelViewPreset::Top
                };
                voxel_camera_set_preset(*vs, app.voxel_cam, kOrder[hit]);
            }
        } else {
            const PillSeg presets[6] = {
                { "##vp_iso",   tr(Str::ViewIso),   false },
                { "##vp_front", tr(Str::ViewFront), false },
                { "##vp_back",  tr(Str::ViewBack),  false },
                { "##vp_left",  tr(Str::ViewLeft),  false },
                { "##vp_right", tr(Str::ViewRight), false },
                { "##vp_top",   tr(Str::ViewTop),   false },
            };
            float tw = 0.0f;
            for (int i = 0; i < 6; ++i)
                tw += ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, presets[i].label).x + pad_x * 2.0f;
            right_start_x = origin.x + avail.x - 12.0f * sc - tw;
            const int hit = draw_segmented_pill(
                dl, ImVec2(origin.x + avail.x - 12.0f * sc, origin.y + 12.0f * sc),
                presets, 6, c, sc, false);
            if (hit >= 0) {
                static constexpr VoxelViewPreset kOrder[6] = {
                    VoxelViewPreset::Iso, VoxelViewPreset::Front, VoxelViewPreset::Back,
                    VoxelViewPreset::Left, VoxelViewPreset::Right, VoxelViewPreset::Top
                };
                voxel_camera_set_preset(*vs, app.voxel_cam, kOrder[hit]);
            }
        }
    }

    // Center [2D | 2.5D | 3D] switcher pill (auto-wraps to row 2 on narrow viewports).
    draw_view_mode_pill(app, dl, origin, avail, left_end_x, right_start_x, c, sc);

    // Bottom-right render option pill.
    if (app.view_mode == ViewMode::Mode3D) {
        const bool is_ortho = app.voxel_cam.is_ortho();
        const PillSeg opts[4] = {
            { "##vo_proj",  tr(is_ortho ? Str::ProjOrtho : Str::ProjPersp), is_ortho },
            { "##vo_shade", tr(app.voxel_cam.unlit ? Str::ShadeFlat : Str::ShadeLit),
              app.voxel_cam.unlit },
            { "##vo_grid",  tr(Str::GridToggle), app.voxel_cam.show_grid },
            { "##vo_fit",   tr(Str::ZoomFit),    false },
        };
        const int hit = draw_segmented_pill(
            dl, ImVec2(origin.x + avail.x - 12.0f * sc, origin.y + avail.y - 12.0f * sc),
            opts, 4, c, sc, true);
        if (hit == 0)      app.voxel_cam.perspective_weight = is_ortho ? 1.0f : 0.0f;
        else if (hit == 1) app.voxel_cam.unlit = !app.voxel_cam.unlit;
        else if (hit == 2) app.voxel_cam.show_grid = !app.voxel_cam.show_grid;
        else if (hit == 3) app.reset_voxel_camera(false);
    } else {
        const PillSeg opts[3] = {
            { "##vo_shade", tr(app.voxel_cam.unlit ? Str::ShadeFlat : Str::ShadeLit),
              app.voxel_cam.unlit },
            { "##vo_grid",  tr(Str::GridToggle), app.voxel_cam.show_grid },
            { "##vo_fit",   tr(Str::ZoomFit),    false },
        };
        const int hit = draw_segmented_pill(
            dl, ImVec2(origin.x + avail.x - 12.0f * sc, origin.y + avail.y - 12.0f * sc),
            opts, 3, c, sc, true);
        if (hit == 0)      app.voxel_cam.unlit = !app.voxel_cam.unlit;
        else if (hit == 1) app.voxel_cam.show_grid = !app.voxel_cam.show_grid;
        else if (hit == 2) app.reset_voxel_camera(false);
    }

    // Bottom-left subtle control hint.
    if (avail.x > 360.0f * sc) {
        const float hfs = ImGui::GetFontSize() * 0.78f;
        const char* hint = tr(app.view_mode == ViewMode::Mode2D ? Str::VoxelHint2D : Str::VoxelHint);
        const ImVec2 hsz = ImGui::GetFont()->CalcTextSizeA(hfs, FLT_MAX, 0.0f, hint);
        const ImVec2 h0(origin.x + 12.0f * sc, origin.y + avail.y - 12.0f * sc - hsz.y);
        dl->AddText(ImGui::GetFont(), hfs, h0, c.text_muted, hint);
    }

    // Orbit / pan / zoom interaction (after pills so pill clicks never start a drag).
    static bool s_orbit_drag = false;
    static bool s_pan_drag = false;
    const ImGuiIO& io = ImGui::GetIO();
    const bool vp_hov = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
    const bool over_ui = ImGui::IsAnyItemHovered() || ImGui::IsAnyItemActive();

    if (vp_hov && !over_ui) {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            if (app.view_mode == ViewMode::Mode2D || io.KeyShift) s_pan_drag = true;
            else s_orbit_drag = true;
        }
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) ||
            ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
            s_pan_drag = true;
        }
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            app.reset_voxel_camera(false);
        }
        if (io.MouseWheel != 0.0f) {
            const float factor = (io.MouseWheel > 0.0f) ? (1.0f / 1.12f) : 1.12f;
            const float ext = std::max({
                (float)vs->width,
                (float)vs->height,
                (float)vs->depth,
                16.0f
            });
            app.voxel_cam.distance = std::clamp(app.voxel_cam.distance * factor,
                                                2.0f, ext * 20.0f);
        }
    }

    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) s_orbit_drag = false;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Right) &&
        !ImGui::IsMouseDown(ImGuiMouseButton_Middle) &&
        !(app.view_mode == ViewMode::Mode2D && ImGui::IsMouseDown(ImGuiMouseButton_Left)) &&
        !(io.KeyShift && ImGui::IsMouseDown(ImGuiMouseButton_Left))) {
        s_pan_drag = false;
    }

    static constexpr float kHalfPi = 1.57079632679f;
    static constexpr float kMax25DPitch = 85.0f * 0.0174532925f;
    if (app.view_mode == ViewMode::Mode2D && s_orbit_drag) {
        s_orbit_drag = false;
        s_pan_drag = true;
    }
    if (s_orbit_drag) {
        app.voxel_cam.yaw -= io.MouseDelta.x * 0.007f;
        const float min_pitch = (app.view_mode == ViewMode::Mode25D) ? 0.0f : -kHalfPi;
        const float max_pitch = (app.view_mode == ViewMode::Mode25D) ? kMax25DPitch : kHalfPi;
        app.voxel_cam.pitch = std::clamp(app.voxel_cam.pitch + io.MouseDelta.y * 0.007f,
                                         min_pitch, max_pitch);
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    } else if (s_pan_drag) {
        float right[3], up[3], dir[3];
        voxel_camera_basis(app.voxel_cam.yaw, app.voxel_cam.pitch, right, up, dir);
        const float half_fov = std::max(10.0f, app.voxel_cam.fov_deg) * 0.5f * 0.0174532925f;
        const float world_per_px = (app.voxel_cam.distance * tanf(half_fov) * 2.0f) /
                                   std::max(1.0f, avail.y);
        const float dx = -io.MouseDelta.x * world_per_px;
        const float dy =  io.MouseDelta.y * world_per_px;
        app.voxel_cam.target[0] += right[0] * dx + up[0] * dy;
        app.voxel_cam.target[1] += right[1] * dx + up[1] * dy;
        app.voxel_cam.target[2] += right[2] * dx + up[2] * dy;
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    }

    // Render the 3D scene on channel 0 AFTER input handling so camera updates
    // take effect on the exact same frame with zero lag; FBO cache skips GL
    // draw calls entirely when camera/frame/size/theme are unchanged.
    dl->ChannelsSetCurrent(0);
    if (use_gl && avail.x >= 4.0f && avail.y >= 4.0f) {
        void* fbo_tex = nullptr;
        if (renderer.voxel_gl().has_fbo()) {
            const ImVec2 fbs = ImGui::GetIO().DisplayFramebufferScale;
            const int fb_w = std::max(1, (int)lroundf(avail.x * fbs.x));
            const int fb_h = std::max(1, (int)lroundf(avail.y * fbs.y));
            const ImVec4 bg_v = ImGui::ColorConvertU32ToFloat4(c.canvas_bg);
            const float bg_rgba[4] = { bg_v.x, bg_v.y, bg_v.z, 1.0f };
            fbo_tex = renderer.voxel_gl().render_to_texture(
                app.voxel_cam, fb_w, fb_h, dark, bg_rgba, renderer.clear_rgb());
        }
        if (fbo_tex) {
            // OpenGL FBO color texture origin is bottom-left -> flip V.
            dl->AddImage(fbo_tex, origin, ImVec2(origin.x + avail.x, origin.y + avail.y),
                         ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
        } else {
            g_voxel_draw_state.renderer = &renderer;
            g_voxel_draw_state.cam = app.voxel_cam;
            g_voxel_draw_state.origin = origin;
            g_voxel_draw_state.size = avail;
            g_voxel_draw_state.dark = dark;
            dl->AddCallback(voxel_draw_callback, &g_voxel_draw_state);
            dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
        }
    } else if (!use_gl && avail.x >= 4.0f && avail.y >= 4.0f) {
        const float max_edge = 640.0f;
        const float k = std::min(1.0f, max_edge / std::max(avail.x, avail.y));
        const int cw = std::clamp((int)lroundf(avail.x * k), 64, 640);
        const int ch = std::clamp((int)lroundf(avail.y * k), 64, 640);
        if (const RgbaImage* cpu = app.voxel_cpu_frame(renderer, cw, ch)) {
            dl->AddImage(renderer.texture_for(*cpu, App::kVoxelCpuTexKey),
                         origin, ImVec2(origin.x + avail.x, origin.y + avail.y));
        }
    }
    dl->ChannelsMerge();
}

static void draw_image_view(App& app, Renderer& renderer, bool dark, const UiColors& c) {
    const float sc = ui_scale();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float wheel = ImGui::IsWindowHovered() ? ImGui::GetIO().MouseWheel : 0.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(origin, ImVec2(origin.x + avail.x, origin.y + avail.y), c.canvas_bg);

    if (!app.has_document()) {
        // Centered studio empty-state drop card with geometric pixel emblem.
        const float cw = std::min(340.0f * sc, avail.x - 32.0f * sc);
        const float ch = 220.0f * sc;
        const ImVec2 c0(origin.x + (avail.x - cw) * 0.5f, origin.y + (avail.y - ch) * 0.5f);
        const ImVec2 c1(c0.x + cw, c0.y + ch);
        dl->AddRectFilled(c0, c1, c.panel_bg, 10.0f * sc);
        dl->AddRect(c0, c1, c.divider, 10.0f * sc, 0, 1.0f);

        // 3x3 pixel-art geometric emblem
        const float px = 10.0f * sc, gap = 3.0f * sc;
        const float emb = 3.0f * px + 2.0f * gap;
        const ImVec2 e0(c0.x + (cw - emb) * 0.5f, c0.y + 28.0f * sc);
        const int pattern[9] = { 2, 1, 0,  1, 2, 1,  0, 1, 2 };
        for (int r = 0; r < 3; ++r) {
            for (int col = 0; col < 3; ++col) {
                const int v = pattern[r * 3 + col];
                const ImU32 fill = (v == 2) ? c.accent : (v == 1) ? c.accent_tint : c.card_hover;
                const ImVec2 p0(e0.x + col * (px + gap), e0.y + r * (px + gap));
                dl->AddRectFilled(p0, ImVec2(p0.x + px, p0.y + px), fill, 2.0f * sc);
            }
        }

        const char* title = tr(Str::EmptyNoFile1);
        const char* hint1 = tr(Str::EmptyNoFile2);
        const char* hint2 = tr(Str::EmptyNoFile3);
        const float lh = ImGui::GetTextLineHeight();
        float y = (e0.y - origin.y) + emb + 18.0f * sc;
        ImGui::SetCursorPos(ImVec2((avail.x - ImGui::CalcTextSize(title).x) * 0.5f, y));
        ImGui::TextColored(c.text_primary_vec, "%s", title);
        y += lh + 6.0f * sc;
        ImGui::SetCursorPos(ImVec2((avail.x - ImGui::CalcTextSize(hint1).x) * 0.5f, y));
        ImGui::TextColored(c.text_muted_vec, "%s", hint1);
        y += lh + 2.0f * sc;
        ImGui::SetCursorPos(ImVec2((avail.x - ImGui::CalcTextSize(hint2).x) * 0.5f, y));
        ImGui::TextColored(c.text_muted_vec, "%s", hint2);
        y += lh + 18.0f * sc;

        const char* btn = tr(Str::EmptyOpenBtn);
        const float bw = ImGui::CalcTextSize(btn).x + 28.0f * sc;
        const float bh = 30.0f * sc;
        ImGui::SetCursorPos(ImVec2((avail.x - bw) * 0.5f, y));
        ImGui::PushStyleColor(ImGuiCol_Button, c.accent_vec);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, c.accent_hover_vec);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, c.accent_hover_vec);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
        if (ImGui::Button(btn, ImVec2(bw, bh))) {
            std::string p = open_file_dialog();
            if (!p.empty()) app.load_file(p);
        }
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::PopStyleColor(4);
        return;
    }

    if (app.uses_spatial_viewport()) {
        draw_voxel_view(app, renderer, dark, c, origin, avail);
        return;
    }

    int key = App::kDocThumbTexKey;
    float comp_scale = 1.0f;
    const RgbaImage* img = pick_display_image(app, renderer, &key, &comp_scale);
    if (!img || img->empty()) {
        const char* msg = tr(Str::EmptyNoPreview);
        ImGui::SetCursorPos(ImVec2((avail.x - ImGui::CalcTextSize(msg).x) * 0.5f,
                                   (avail.y - ImGui::GetTextLineHeight()) * 0.5f));
        ImGui::TextColored(c.text_muted_vec, "%s", msg);
        return;
    }

    if (app.fit_next_frame) {
        const float pad = 24.0f * sc;
        const float aw = std::max(16.0f, avail.x - pad * 2.0f);
        const float ah = std::max(16.0f, avail.y - pad * 2.0f);
        app.zoom = std::clamp(std::min(aw / (float)img->width, ah / (float)img->height),
                              App::kZoomMin, App::kZoomMax);
        app.fit_next_frame = false;
    }

    auto apply_zoom = [&](float z2eff, const ImVec2& anchor, const ImVec2& vp) {
        z2eff = std::clamp(z2eff, App::kZoomMin * comp_scale, App::kZoomMax * comp_scale);
        app.pan_x = vp.x - anchor.x * z2eff;
        app.pan_y = vp.y - anchor.y * z2eff;
        clamp_pan(app.pan_x, (float)img->width * z2eff, avail.x);
        clamp_pan(app.pan_y, (float)img->height * z2eff, avail.y);
        app.zoom = z2eff / comp_scale;
    };

    float zcur = app.zoom * comp_scale;
    ImVec2 disp((float)img->width * zcur, (float)img->height * zcur);
    clamp_pan(app.pan_x, disp.x, avail.x);
    clamp_pan(app.pan_y, disp.y, avail.y);

    const ImVec2 pos(image_origin(disp.x, avail.x, app.pan_x),
                     image_origin(disp.y, avail.y, app.pan_y));
    const ImVec2 ip0(origin.x + pos.x, origin.y + pos.y);
    const ImVec2 ip1(ip0.x + disp.x, ip0.y + disp.y);
    draw_checker(dl, renderer, dark, ip0, ip1, 10.0f * sc);
    dl->AddImage(renderer.texture_for(*img, key), ip0, ip1);
    dl->AddRect(ImVec2(ip0.x - 1.0f, ip0.y - 1.0f),
                ImVec2(ip1.x + 1.0f, ip1.y + 1.0f), c.img_frame, 0.0f, 0, 1.0f);

    // Top-left high-contrast info pill: [477% | 12 / 72]
    float left_end_x = origin.x + 12.0f * sc;
    {
        char zoom_txt[24], frame_txt[32];
        snprintf(zoom_txt, sizeof(zoom_txt), "%.0f%%", app.zoom * 100.0f);
        const bool multi = app.frame_count() > 1;
        if (multi) snprintf(frame_txt, sizeof(frame_txt), "%d / %d",
                            app.current_frame + 1, app.frame_count());
        const float fs = ImGui::GetFontSize() * 0.86f;
        const ImVec2 zsz = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, zoom_txt);
        const ImVec2 fsz = multi ? ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, frame_txt)
                                 : ImVec2(0, 0);
        const float px = 10.0f * sc, ph = 26.0f * sc, sep_gap = 15.0f * sc;
        const float pw = px * 2.0f + zsz.x + (multi ? sep_gap + fsz.x : 0.0f);
        const ImVec2 p0(origin.x + 12.0f * sc, origin.y + 12.0f * sc);
        const ImVec2 p1(p0.x + pw, p0.y + ph);
        dl->AddRectFilled(p0, p1, c.pill_bg, 7.0f * sc);
        dl->AddRect(p0, p1, c.pill_border, 7.0f * sc, 0, 1.0f);
        dl->AddText(ImGui::GetFont(), fs,
                    ImVec2(p0.x + px, p0.y + (ph - zsz.y) * 0.5f), c.pill_text, zoom_txt);
        if (multi) {
            const float sx = p0.x + px + zsz.x + sep_gap * 0.5f;
            dl->AddLine(ImVec2(sx, p0.y + 6.0f * sc), ImVec2(sx, p1.y - 6.0f * sc),
                        c.pill_border, 1.0f);
            dl->AddText(ImGui::GetFont(), fs,
                        ImVec2(p0.x + px + zsz.x + sep_gap, p0.y + (ph - fsz.y) * 0.5f),
                        c.pill_text, frame_txt);
        }
        left_end_x = p1.x;
    }

    // Top-right unified floating zoom pill: [Fit | 1:1 | - | +]
    float right_start_x = origin.x + avail.x - 12.0f * sc;
    {
        const float fs = ImGui::GetFontSize() * 0.86f;
        const char* fit_lbl = tr(Str::ZoomFit);
        const ImVec2 fsz = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, fit_lbl);
        const ImVec2 osz = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, "1:1");
        const float seg_h = 26.0f * sc;
        const float seg_w[4] = { fsz.x + 18.0f * sc, osz.x + 16.0f * sc, 26.0f * sc, 26.0f * sc };
        const float total_w = seg_w[0] + seg_w[1] + seg_w[2] + seg_w[3];
        const ImVec2 b0(origin.x + avail.x - total_w - 12.0f * sc, origin.y + 12.0f * sc);
        const ImVec2 b1(b0.x + total_w, b0.y + seg_h);
        right_start_x = b0.x;

        dl->AddRectFilled(b0, b1, c.pill_bg, 7.0f * sc);

        auto zoom_centered = [&](float z2eff) {
            const ImVec2 vp(avail.x * 0.5f, avail.y * 0.5f);
            apply_zoom(z2eff, ImVec2((vp.x - pos.x) / zcur, (vp.y - pos.y) / zcur), vp);
        };

        float cur_x = b0.x;
        const char* ids[4] = { "##z_fit", "##z_11", "##z_out", "##z_in" };
        for (int i = 0; i < 4; ++i) {
            const ImVec2 s0(cur_x, b0.y);
            const ImVec2 s1(cur_x + seg_w[i], b1.y);
            ImGui::SetCursorScreenPos(s0);
            const bool clicked = ImGui::InvisibleButton(ids[i], ImVec2(seg_w[i], seg_h));
            const bool hov = ImGui::IsItemHovered();
            if (hov) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ImDrawFlags flags = (i == 0) ? ImDrawFlags_RoundCornersLeft
                                  : (i == 3) ? ImDrawFlags_RoundCornersRight
                                             : ImDrawFlags_RoundCornersNone;
                dl->AddRectFilled(s0, s1, c.pill_hover, 7.0f * sc, flags);
            }
            if (i > 0) {
                dl->AddLine(ImVec2(s0.x, b0.y + 5.0f * sc), ImVec2(s0.x, b1.y - 5.0f * sc),
                            c.pill_border, 1.0f);
            }
            const float cx = (s0.x + s1.x) * 0.5f;
            const float cy = (s0.y + s1.y) * 0.5f;
            if (i == 0) {
                dl->AddText(ImGui::GetFont(), fs,
                            ImVec2(cx - fsz.x * 0.5f, cy - fsz.y * 0.5f), c.pill_text, fit_lbl);
                if (clicked) {
                    const float pad = 24.0f * sc;
                    const float aw = std::max(16.0f, avail.x - pad * 2.0f);
                    const float ah = std::max(16.0f, avail.y - pad * 2.0f);
                    zoom_centered(std::min(aw / (float)img->width, ah / (float)img->height));
                }
            } else if (i == 1) {
                dl->AddText(ImGui::GetFont(), fs,
                            ImVec2(cx - osz.x * 0.5f, cy - osz.y * 0.5f), c.pill_text, "1:1");
                if (clicked) zoom_centered(comp_scale);
            } else if (i == 2) {
                const float r = 4.5f * sc;
                dl->AddLine(ImVec2(cx - r, cy), ImVec2(cx + r, cy), c.pill_text,
                            std::max(1.3f, 1.5f * sc));
                if (clicked) zoom_centered(zcur / 1.25f);
            } else {
                const float r = 4.5f * sc;
                const float lw = std::max(1.3f, 1.5f * sc);
                dl->AddLine(ImVec2(cx - r, cy), ImVec2(cx + r, cy), c.pill_text, lw);
                dl->AddLine(ImVec2(cx, cy - r), ImVec2(cx, cy + r), c.pill_text, lw);
                if (clicked) zoom_centered(zcur * 1.25f);
            }
            cur_x += seg_w[i];
        }
        dl->AddRect(b0, b1, c.pill_border, 7.0f * sc, 0, 1.0f);
    }

    draw_view_mode_pill(app, dl, origin, avail, left_end_x, right_start_x, c, sc);

    if (app.show_minimap)
        draw_minimap(app, renderer, dark, c, *img, key, avail, pos, disp, zcur);

    // Handle 2D pan/zoom AFTER floating pills & minimap so pill clicks never pan.
    static bool s_2d_drag = false;
    const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
    const bool over_ui = ImGui::IsAnyItemHovered() || ImGui::IsAnyItemActive();
    if (hovered && !over_ui && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        s_2d_drag = true;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        s_2d_drag = false;
    if (s_2d_drag) {
        app.pan_x += ImGui::GetIO().MouseDelta.x;
        app.pan_y += ImGui::GetIO().MouseDelta.y;
        clamp_pan(app.pan_x, disp.x, avail.x);
        clamp_pan(app.pan_y, disp.y, avail.y);
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    } else if (hovered && !over_ui) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    if (hovered && !over_ui && wheel != 0.0f) {
        const ImVec2 vp(ImGui::GetIO().MousePos.x - origin.x,
                        ImGui::GetIO().MousePos.y - origin.y);
        apply_zoom(zcur * (wheel > 0.0f ? 1.1f : (1.0f / 1.1f)),
                   ImVec2((vp.x - pos.x) / zcur, (vp.y - pos.y) / zcur), vp);
    }
}

// ---- playback bar & custom filmstrip ----------------------------------------
static void draw_playback(App& app, const UiColors& c) {
    const float sc = ui_scale();
    const int n = app.frame_count();
    const bool disabled = (n <= 0);
    const float btn_h = 26.0f * sc;
    const float sq_w = 28.0f * sc;
    const float gap = 5.0f * sc;

    // Primary accent Play/Pause button with vector triangle / pause bars.
    const char* play_lbl = app.playing ? tr(Str::Pause) : tr(Str::Play);
    const float fs = ImGui::GetFontSize() * 0.90f;
    const ImVec2 lsz = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, play_lbl);
    const float play_w = 12.0f * sc + 12.0f * sc + lsz.x + 12.0f * sc;
    if (ImGui::InvisibleButton("##play_btn", ImVec2(play_w, btn_h)) && !disabled) {
        app.playing = !app.playing;
        app.play_accum = 0.0;
    }
    {
        const bool hov = !disabled && ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(mn, mx,
                          disabled ? c.card_bg : (hov ? c.accent_hover : c.accent), 6.0f * sc);
        const ImU32 fg = disabled ? c.text_muted : IM_COL32(255, 255, 255, 255);
        const float ix = mn.x + 13.0f * sc;
        const float iy = (mn.y + mx.y) * 0.5f;
        if (app.playing) {
            dl->AddRectFilled(ImVec2(ix - 3.5f * sc, iy - 4.5f * sc),
                              ImVec2(ix - 0.8f * sc, iy + 4.5f * sc), fg, 0.8f * sc);
            dl->AddRectFilled(ImVec2(ix + 1.2f * sc, iy - 4.5f * sc),
                              ImVec2(ix + 3.9f * sc, iy + 4.5f * sc), fg, 0.8f * sc);
        } else {
            dl->AddTriangleFilled(ImVec2(ix - 3.0f * sc, iy - 4.8f * sc),
                                  ImVec2(ix - 3.0f * sc, iy + 4.8f * sc),
                                  ImVec2(ix + 4.6f * sc, iy), fg);
        }
        dl->AddText(ImGui::GetFont(), fs,
                    ImVec2(mn.x + 23.0f * sc, iy - lsz.y * 0.5f), fg, play_lbl);
    }

    ImGui::SameLine(0.0f, gap);
    if (transport_icon_btn("##stop", sq_w, btn_h, 0, disabled, c)) app.stop_playback();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr(Str::Stop));
    ImGui::SameLine(0.0f, gap);
    if (transport_icon_btn("##first", sq_w, btn_h, 1, disabled, c)) app.current_frame = 0;
    ImGui::SameLine(0.0f, gap);
    if (transport_icon_btn("##prev", sq_w, btn_h, 2, disabled, c))
        app.current_frame = (app.current_frame + n - 1) % n;
    ImGui::SameLine(0.0f, gap);
    if (transport_icon_btn("##next", sq_w, btn_h, 3, disabled, c))
        app.current_frame = (app.current_frame + 1) % n;
    ImGui::SameLine(0.0f, gap);
    if (transport_icon_btn("##last", sq_w, btn_h, 4, disabled, c)) app.current_frame = n - 1;

    if (!disabled) {
        ImGui::SameLine(0.0f, 14.0f * sc);
        int f = app.current_frame + 1;
        const float slider_w = std::max(100.0f * sc, ImGui::GetContentRegionAvail().x - 86.0f * sc);
        ImGui::SetNextItemWidth(std::min(240.0f * sc, slider_w));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.0f * sc, 4.5f * sc));
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 12.0f * sc);
        if (ImGui::SliderInt("##frame", &f, 1, n, "")) {
            app.current_frame = f - 1;
            app.play_accum = 0.0;
        }
        ImGui::PopStyleVar(2);
        ImGui::SameLine(0.0f, 10.0f * sc);
        char readout[32];
        snprintf(readout, sizeof(readout), "%d / %d", app.current_frame + 1, n);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (btn_h - ImGui::GetTextLineHeight()) * 0.5f);
        ImGui::TextColored(c.text_muted_vec, "%s", readout);
    }
}

static void draw_filmstrip(App& app, Renderer& renderer, bool dark, const UiColors& c) {
    const int n = app.frame_count();
    if (n == 0) {
        ImGui::TextColored(c.text_muted_vec, "%s", tr(Str::EmptyNoFrames));
        return;
    }
    const float sc = ui_scale();
    ImGui::BeginChild("strip_scroll", ImVec2(0, 0), false, ImGuiWindowFlags_NoScrollbar);
    if (ImGui::IsWindowHovered() && !ImGui::IsAnyItemActive()) {
        if (float w = ImGui::GetIO().MouseWheel; w != 0.0f)
            ImGui::SetScrollX(ImGui::GetScrollX() - w * 72.0f * sc);
    }
    const float card_h = std::max(54.0f * sc, ImGui::GetContentRegionAvail().y - 2.0f * sc);
    const float card_w = card_h;
    const float pad = 4.0f * sc;
    const float inner = card_h - pad * 2.0f;
    const float badge_fs = ImGui::GetFontSize() * 0.72f;
    const float card_gap = 8.0f * sc;
    const float stride = card_w + card_gap;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const bool is_v14 = (app.doc.v14 != nullptr);
    const bool is_vox = (app.doc.voxel != nullptr);
    const bool pre_fit = is_v14 || is_vox;
    app.filmstrip_pending = false;
    int thumb_budget = 3;
    const float scroll_x = ImGui::GetScrollX();
    const float vis_w = ImGui::GetContentRegionAvail().x;
    const int first = std::max(0, (int)floorf(scroll_x / stride) - 1);
    const int last = std::min(n - 1, (int)ceilf((scroll_x + vis_w) / stride) + 1);
    if (first > 0) {
        ImGui::Dummy(ImVec2(first * stride, card_h));
        ImGui::SameLine(0.0f, 0.0f);
    }

    for (int i = first; i <= last; ++i) {
        const RgbaImage& img = app.doc.frame_images[i].image;
        if (img.empty()) continue;

        ImGui::PushID(i);
        const bool clicked = ImGui::InvisibleButton("##f", ImVec2(card_w, card_h));
        const bool hov = ImGui::IsItemHovered();
        const bool cur = (app.current_frame == i);
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (clicked) { app.current_frame = i; app.play_accum = 0.0; }

        const int dms = app.effective_frame_duration_ms(i);
        if (hov)
            ImGui::SetTooltip(tr(Str::FilmstripTooltip), i + 1, dms,
                              tr(app.doc.frame_images[i].duration_ms > 0
                                     ? Str::TooltipExplicit : Str::TooltipDefault));

        const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
        dl->AddRectFilled(mn, mx, cur ? c.accent_tint : (hov ? c.card_hover : c.card_bg), 6.0f * sc);

        // Square inner checkerboard box; v1.4 textures are already square-fitted
        // via fit_square_nearest, so drawing full-box preserves true aspect ratio.
        const ImVec2 tp0(mn.x + pad, mn.y + pad);
        const ImVec2 tp1(tp0.x + inner, tp0.y + inner);
        draw_checker(dl, renderer, dark, tp0, tp1, 6.0f * sc);
        void* ftex = is_vox ? app.voxel_filmstrip_texture(renderer, i, thumb_budget)
                   : is_v14 ? app.v14_filmstrip_texture(renderer, i, thumb_budget)
                            : renderer.texture_for(img, i);
        if (ftex) {
            if (pre_fit) {
                dl->AddImage(ftex, tp0, tp1);
            } else {
                const float k = std::min(inner / (float)img.width, inner / (float)img.height);
                const ImVec2 isz((float)img.width * k, (float)img.height * k);
                const ImVec2 ip0(tp0.x + (inner - isz.x) * 0.5f,
                                 tp0.y + (inner - isz.y) * 0.5f);
                dl->AddImage(ftex, ip0, ImVec2(ip0.x + isz.x, ip0.y + isz.y));
            }
        }

        if (cur)
            dl->AddRect(mn, mx, c.accent, 6.0f * sc, 0, 2.0f * sc);
        else
            dl->AddRect(mn, mx, hov ? c.text_muted : c.divider, 6.0f * sc, 0, 1.0f);

        // Top-left frame index pill
        char idx_cap[16];
        snprintf(idx_cap, sizeof(idx_cap), "%d", i + 1);
        const ImVec2 isz_t = ImGui::GetFont()->CalcTextSizeA(badge_fs, FLT_MAX, 0.0f, idx_cap);
        const ImVec2 i0(mn.x + 4.0f * sc, mn.y + 4.0f * sc);
        dl->AddRectFilled(i0, ImVec2(i0.x + isz_t.x + 7.0f * sc, i0.y + isz_t.y + 3.0f * sc),
                          cur ? c.accent : c.badge_bg, 3.0f * sc);
        dl->AddText(ImGui::GetFont(), badge_fs,
                    ImVec2(i0.x + 3.5f * sc, i0.y + 1.5f * sc), c.badge_text, idx_cap);

        // Bottom-right duration pill
        char dur_cap[20];
        snprintf(dur_cap, sizeof(dur_cap), "%dms", dms);
        const ImVec2 dsz = ImGui::GetFont()->CalcTextSizeA(badge_fs, FLT_MAX, 0.0f, dur_cap);
        const ImVec2 d1(mx.x - 4.0f * sc, mx.y - 4.0f * sc);
        const ImVec2 d0(d1.x - dsz.x - 7.0f * sc, d1.y - dsz.y - 3.0f * sc);
        dl->AddRectFilled(d0, d1, c.badge_bg, 3.0f * sc);
        dl->AddText(ImGui::GetFont(), badge_fs,
                    ImVec2(d0.x + 3.5f * sc, d0.y + 1.5f * sc), c.badge_text, dur_cap);

        ImGui::PopID();
        if (i < last) ImGui::SameLine(0.0f, card_gap);
    }
    if (last < n - 1) {
        ImGui::SameLine(0.0f, card_gap);
        ImGui::Dummy(ImVec2((n - 1 - last) * stride - card_gap, card_h));
    }
    ImGui::EndChild();
}

// ---- right column: spec chips, metadata & layers ----------------------------
static void draw_spec_chip(ImDrawList* dl, const UiColors& c, const ImVec2& p0,
                           const ImVec2& p1, const char* label, const char* value) {
    const float sc = ui_scale();
    dl->AddRectFilled(p0, p1, c.card_bg, 6.0f * sc);
    dl->AddRect(p0, p1, c.divider, 6.0f * sc, 0, 1.0f);
    const float lfs = ImGui::GetFontSize() * 0.76f;
    const float vfs = ImGui::GetFontSize() * 0.94f;
    dl->AddText(ImGui::GetFont(), lfs, ImVec2(p0.x + 8.0f * sc, p0.y + 5.0f * sc),
                c.text_muted, label);
    dl->AddText(ImGui::GetFont(), vfs, ImVec2(p0.x + 8.0f * sc, p0.y + 6.0f * sc + lfs + 2.0f * sc),
                c.text_primary, value);
}

static void draw_metadata_panel(App& app, const UiColors& c) {
    const float sc = ui_scale();
    if (!app.has_document()) {
        ImGui::TextColored(c.text_muted_vec, "%s", tr(Str::EmptyNoFile1));
        return;
    }
    const auto& d = app.doc;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float gap = 6.0f * sc;
    const float chip_w = (avail_w - gap) * 0.5f;
    const float chip_h = 44.0f * sc;
    const ImVec2 s0 = ImGui::GetCursorScreenPos();

    char size_val[48] = "-", frames_val[16], layers_val[16], ver_val[32] = "-";
    if (d.scene.width > 0 && d.scene.height > 0) {
        if (d.scene.depth > 0)
            snprintf(size_val, sizeof(size_val), "%dx%dx%d",
                     d.scene.width, d.scene.height, d.scene.depth);
        else
            snprintf(size_val, sizeof(size_val), "%dx%d", d.scene.width, d.scene.height);
    }
    snprintf(frames_val, sizeof(frames_val), "%d", app.frame_count());
    snprintf(layers_val, sizeof(layers_val), "%d", (int)d.layers.size());
    if (d.version_major > 0) {
        if (d.version_minor > 0)
            snprintf(ver_val, sizeof(ver_val), "v%d.%d", d.version_major, d.version_minor);
        else
            snprintf(ver_val, sizeof(ver_val), "v%d", d.version_major);
    }

    std::string dim_val = d.scene.dimension;
    if (!dim_val.empty() && to_lower_ascii(dim_val).find('d') == std::string::npos) dim_val += "D";

    draw_spec_chip(dl, c, s0, ImVec2(s0.x + chip_w, s0.y + chip_h),
                   dim_val.empty() ? "PX" : dim_val.c_str(), size_val);
    draw_spec_chip(dl, c, ImVec2(s0.x + chip_w + gap, s0.y),
                   ImVec2(s0.x + avail_w, s0.y + chip_h), tr(Str::PanelFrames), frames_val);
    const float r2y = s0.y + chip_h + gap;
    draw_spec_chip(dl, c, ImVec2(s0.x, r2y),
                   ImVec2(s0.x + chip_w, r2y + chip_h), tr(Str::PanelLayers), layers_val);
    draw_spec_chip(dl, c, ImVec2(s0.x + chip_w + gap, r2y),
                   ImVec2(s0.x + avail_w, r2y + chip_h), tr(Str::MetaVersion), ver_val);
    ImGui::Dummy(ImVec2(avail_w, chip_h * 2.0f + gap + 10.0f * sc));

    const float label_fs = ImGui::GetFontSize() * 0.78f;
    auto kv = [&](const char* label, const std::string& raw, bool is_time = false) {
        if (raw.empty()) return;
        const std::string disp = is_time ? format_iso_short(raw) : raw;
        const ImVec2 lp = ImGui::GetCursorScreenPos();
        dl->AddText(ImGui::GetFont(), label_fs, lp, c.text_muted, label);
        ImGui::Dummy(ImVec2(0.0f, label_fs + 1.0f * sc));
        ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + avail_w);
        ImGui::TextColored(c.text_primary_vec, "%s", disp.c_str());
        ImGui::PopTextWrapPos();
        if (is_time && disp != raw && ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", raw.c_str());
        ImGui::Dummy(ImVec2(0.0f, 6.0f * sc));
    };

    kv(tr(Str::MetaTitle),          d.meta.title);
    kv(tr(Str::MetaGenerator),      d.meta.generator);
    kv(tr(Str::MetaVersion),        d.meta.version);
    kv(tr(Str::MetaContentType),    d.meta.content_type);
    kv(tr(Str::MetaCreatedAt),      d.meta.created_at, true);
    kv(tr(Str::MetaUpdatedAt),      d.meta.updated_at, true);
    kv(tr(Str::MetaPalette),        d.meta.palette_id);
    kv(tr(Str::MetaPaletteVersion), d.meta.palette_version);
    kv(tr(Str::MetaColorDepth),     d.scene.color_depth);
    kv(tr(Str::MetaCoordinate),     d.scene.coordinate);
    if (d.voxel) {
        char vbuf[32];
        snprintf(vbuf, sizeof(vbuf), "%zu", d.voxel->total_voxels);
        kv(tr(Str::MetaVoxels), vbuf);
        kv(tr(Str::MetaSourcePlane), d.voxel->source_plane);
    }
}

static void draw_layer_panel(App& app, const UiColors& c) {
    if (app.doc.layers.empty()) {
        ImGui::TextColored(c.text_muted_vec, "%s", tr(Str::LayersNone));
        return;
    }
    const bool live = app.doc.has_layer_previews();
    const bool has_v14 = (app.doc.v14 != nullptr);
    const bool has_vox = (app.doc.voxel != nullptr);
    for (size_t i = 0; i < app.doc.layers.size(); ++i) {
        auto& ly = app.doc.layers[i];
        bool is_group = false;
        if (has_vox && !app.doc.voxel->frames.empty() &&
            i < app.doc.voxel->frames[0].layers.size()) {
            is_group = app.doc.voxel->frames[0].layers[i].is_group;
        }
        bool v = ly.visible;
        const bool can_toggle = has_vox ? !is_group : (has_v14 || !ly.preview.empty());
        if (!can_toggle) {
            ImGui::BeginDisabled();
            ImGui::Checkbox(ly.name.c_str(), &v);
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr(Str::LayerNoPreview));
        } else if (ImGui::Checkbox(ly.name.c_str(), &v) && v != ly.visible) {
            ly.visible = v;
            app.mark_layers_changed();
        }
        if (!ly.visible) {
            ImGui::SameLine();
            ImGui::TextColored(c.text_muted_vec, "%s", tr(Str::LayerHidden));
        }
    }
    ImGui::Dummy(ImVec2(0.0f, 4.0f * ui_scale()));
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(c.text_muted_vec, "%s",
                       tr(has_vox ? Str::LayersNoteSpatial
                                  : (live ? Str::LayersNoteLive : Str::LayersNote)));
    ImGui::PopTextWrapPos();
}

// ---- studio dropdown menu helpers ------------------------------------------
static bool begin_studio_menu(const char* label, float min_w, float s) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f * s, 6.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 8.0f * s);
    ImGui::SetNextWindowSizeConstraints(ImVec2(min_w, 0.0f), ImVec2(FLT_MAX, FLT_MAX));
    const bool open = ImGui::BeginMenu(label);
    if (open) {
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * s, 2.0f * s));
        return true;
    }
    ImGui::PopStyleVar(2);
    return false;
}

static void end_studio_menu() {
    ImGui::PopStyleVar(1); // ItemSpacing
    ImGui::EndMenu();
    ImGui::PopStyleVar(2); // WindowPadding, PopupRounding
}

static bool studio_menu_item(const char* label, bool selected, bool checkable,
                             const UiColors& c) {
    const float s = ui_scale();
    const float h = 28.0f * s;
    const float fs = ImGui::GetFontSize();
    const float text_w = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, label).x;
    const float min_row_w = text_w + (checkable ? 44.0f * s : 24.0f * s);
    const float w = std::max(ImGui::GetContentRegionAvail().x, min_row_w);
    const bool clicked = ImGui::InvisibleButton(label, ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered();
    const bool act = ImGui::IsItemActive();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    if (act)      dl->AddRectFilled(mn, mx, c.accent_tint, 5.0f * s);
    else if (hov) dl->AddRectFilled(mn, mx, c.card_hover, 5.0f * s);

    const ImU32 fg = (hov || (checkable && selected)) ? c.text_primary : c.text_primary;
    const float ty = mn.y + (h - fs) * 0.5f;
    dl->AddText(ImGui::GetFont(), fs, ImVec2(mn.x + 10.0f * s, ty), fg, label);

    if (checkable && selected) {
        const float cx = mx.x - 14.0f * s;
        const float cy = (mn.y + mx.y) * 0.5f;
        const ImVec2 pts[3] = {
            ImVec2(cx - 4.5f * s, cy + 0.0f * s),
            ImVec2(cx - 1.2f * s, cy + 3.4f * s),
            ImVec2(cx + 4.8f * s, cy - 3.2f * s),
        };
        dl->AddPolyline(pts, 3, c.accent, ImDrawFlags_None, std::max(1.5f, 1.8f * s));
    }
    if (clicked) ImGui::CloseCurrentPopup();
    return clicked;
}

static void studio_menu_sep(const UiColors& c) {
    const float s = ui_scale();
    const float w = std::max(40.0f * s, ImGui::GetContentRegionAvail().x);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float y = floorf(p.y + 4.0f * s) + 0.5f;
    ImGui::GetWindowDrawList()->AddLine(
        ImVec2(p.x + 6.0f * s, y), ImVec2(p.x + w - 6.0f * s, y), c.divider, 1.0f);
    ImGui::Dummy(ImVec2(w, 9.0f * s));
}

static void studio_menu_status(const char* label, bool active, const UiColors& c) {
    const float s = ui_scale();
    const float h = 24.0f * s;
    const float fs = ImGui::GetFontSize() * 0.86f;
    const float text_w = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, label).x;
    const float w = std::max(ImGui::GetContentRegionAvail().x, text_w + 30.0f * s);
    ImGui::InvisibleButton(label, ImVec2(w, h));
    const ImVec2 mn = ImGui::GetItemRectMin();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 dot = active ? IM_COL32(52, 211, 153, 255) : c.text_muted;
    dl->AddCircleFilled(ImVec2(mn.x + 13.0f * s, mn.y + h * 0.5f), 3.2f * s, dot, 12);
    dl->AddText(ImGui::GetFont(), fs,
                ImVec2(mn.x + 22.0f * s, mn.y + (h - fs) * 0.5f), c.text_muted, label);
}

// ---- top-level layout -------------------------------------------------------
void render_ui(App& app, Renderer& renderer) {
    if (!app.view_config_applied) {
        app.view_config_applied = true;
        const ViewConfig cfg = load_view_config();
        app.show_list_panel = cfg.show_list;
        app.show_info_panel = cfg.show_info;
        app.show_minimap    = cfg.show_minimap;
        const float sc = ui_scale();
        if (cfg.list_w > 0.0f) app.list_panel_width = cfg.list_w * sc;
        if (cfg.info_w > 0.0f) app.info_panel_width = cfg.info_w * sc;
        if (cfg.map_ox > 0.0f) app.minimap_off_x = cfg.map_ox * sc;
        if (cfg.map_oy > 0.0f) app.minimap_off_y = cfg.map_oy * sc;
        app.theme_mode = theme_mode_from_int(cfg.theme);
    }
    renderer.apply_theme(app.theme_mode);

    const bool dark = is_dark_theme(app.theme_mode);
    const UiColors c = ui_colors(dark);
    const float s = ui_scale();

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::Begin("main_root", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                 ImGuiWindowFlags_MenuBar);

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f * s, 6.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f * s, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f * s);
    ImGui::PushStyleColor(ImGuiCol_Header, ImGui::ColorConvertU32ToFloat4(c.card_hover));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImGui::ColorConvertU32ToFloat4(c.card_hover));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImGui::ColorConvertU32ToFloat4(c.accent_tint));
    if (ImGui::BeginMenuBar()) {
        ImGui::Dummy(ImVec2(4.0f * s, 0.0f));
        if (begin_studio_menu(tr(Str::MenuFile), 196.0f * s, s)) {
            if (studio_menu_item(tr(Str::MenuOpen), false, false, c)) {
                std::string p = open_file_dialog();
                if (!p.empty()) app.load_file(p);
            }
            studio_menu_sep(c);
#ifdef _WIN32
            RegState rs = query_pxb_registration();
            auto assoc_status_tooltips = [&rs]() {
                if (!ImGui::IsItemHovered()) return;
                std::string tip = rs.exe_path;
                if (rs.userchoice_override) {
                    if (!tip.empty()) tip += "\n";
                    tip += tr(Str::AssocUserChoiceHint);
                }
                if (!tip.empty()) ImGui::SetTooltip("%s", tip.c_str());
            };
            const bool reg = rs.registered();
            studio_menu_status(tr(reg ? Str::AssocRegistered : Str::AssocNotRegistered), reg, c);
            assoc_status_tooltips();
            if (studio_menu_item(tr(reg ? Str::AssocUnregister : Str::AssocRegister),
                                 false, false, c))
                run_association(!reg);
            if (rs.hklm_open_verb) {
                studio_menu_status(tr(Str::AssocSystemLevelLeftover), false, c);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", tr(Str::AssocHklmLeftoverDetail));
            }
#else
            studio_menu_status(tr(Str::AssocWinOnly), false, c);
#endif
            studio_menu_sep(c);
            if (studio_menu_item(tr(Str::MenuQuit), false, false, c)) {
                SDL_Event q;
                q.type = SDL_EVENT_QUIT;
                SDL_PushEvent(&q);
            }
            end_studio_menu();
        }
        if (begin_studio_menu(tr(Str::MenuView), 176.0f * s, s)) {
            if (studio_menu_item(tr(Str::MenuMinimap), app.show_minimap, true, c))
                app.show_minimap = !app.show_minimap;
            if (studio_menu_item(tr(Str::MenuFileList), app.show_list_panel, true, c))
                app.show_list_panel = !app.show_list_panel;
            if (studio_menu_item(tr(Str::MenuInfoLayers), app.show_info_panel, true, c))
                app.show_info_panel = !app.show_info_panel;
            if (app.has_document()) {
                studio_menu_sep(c);
                if (studio_menu_item(tr(Str::MenuMode2D), app.view_mode == ViewMode::Mode2D, true, c))
                    app.set_view_mode(ViewMode::Mode2D);
                if (studio_menu_item(tr(Str::MenuMode25D), app.view_mode == ViewMode::Mode25D, true, c))
                    app.set_view_mode(ViewMode::Mode25D);
                if (studio_menu_item(tr(Str::MenuMode3D), app.view_mode == ViewMode::Mode3D, true, c))
                    app.set_view_mode(ViewMode::Mode3D);
            }
            end_studio_menu();
        }
        if (begin_studio_menu(tr(Str::MenuTheme), 156.0f * s, s)) {
            const struct { Str label; ThemeMode mode; } items[] = {
                { Str::ThemeSystem, ThemeMode::System },
                { Str::ThemeDark,   ThemeMode::Dark },
                { Str::ThemeLight,  ThemeMode::Light },
            };
            for (const auto& it : items) {
                if (studio_menu_item(tr(it.label), app.theme_mode == it.mode, true, c))
                    app.theme_mode = it.mode;
            }
            end_studio_menu();
        }
        if (begin_studio_menu(tr(Str::MenuLang), 150.0f * s, s)) {
            const bool zh = (current_lang() == Lang::zh);
            if (studio_menu_item(tr(Str::LangZh), zh, true, c)) set_lang(Lang::zh);
            if (studio_menu_item(tr(Str::LangEn), !zh, true, c)) set_lang(Lang::en);
            end_studio_menu();
        }
        if (begin_studio_menu(tr(Str::MenuHelp), 150.0f * s, s)) {
            if (studio_menu_item(tr(Str::MenuAbout), false, false, c)) {
#ifdef _WIN32
                show_about_dialog(renderer.window_handle());
#else
                app.show_about = true;
#endif
            }
            end_studio_menu();
        }

        // Right-aligned quick panel toggles in the menu bar.
        // Use GetFrameHeight() (menu bar height), NOT GetWindowHeight() (full root height).
        const float tbw = 26.0f * s, tbh = 22.0f * s, tbgap = 4.0f * s;
        const float bar_h = ImGui::GetFrameHeight();
        const float right_group = tbw * 3.0f + tbgap * 2.0f + 10.0f * s;
        const float tx = ImGui::GetWindowWidth() - right_group;
        const float ty = (bar_h - tbh) * 0.5f;
        if (tx > ImGui::GetCursorPosX() + 16.0f * s) {
            ImGui::SetCursorPos(ImVec2(tx, ty));
            if (icon_toggle_button("##tb_list", app.show_list_panel, c, tbw, tbh, 0,
                                   tr(Str::MenuFileList)))
                app.show_list_panel = !app.show_list_panel;
            ImGui::SetCursorPos(ImVec2(tx + tbw + tbgap, ty));
            if (icon_toggle_button("##tb_info", app.show_info_panel, c, tbw, tbh, 1,
                                   tr(Str::MenuInfoLayers)))
                app.show_info_panel = !app.show_info_panel;
            ImGui::SetCursorPos(ImVec2(tx + (tbw + tbgap) * 2.0f, ty));
            if (icon_toggle_button("##tb_map", app.show_minimap, c, tbw, tbh, 2,
                                   tr(Str::MenuMinimap)))
                app.show_minimap = !app.show_minimap;
        }
        ImGui::EndMenuBar();
    }
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(3);

    // 1px hairline under menu bar.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        ImGui::GetWindowDrawList()->AddLine(p, ImVec2(p.x + w, p.y), c.divider, 1.0f);
        ImGui::Dummy(ImVec2(w, 1.0f));
    }

    const ImGuiIO& kio = ImGui::GetIO();
    if (!kio.WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            if (app.show_about) app.show_about = false;
            else { SDL_Event q; q.type = SDL_EVENT_QUIT; SDL_PushEvent(&q); }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true))  navigate_siblings(app, -1);
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, true)) navigate_siblings(app, +1);
        if (app.has_document()) {
            if (ImGui::IsKeyPressed(ImGuiKey_F1, false)) app.set_view_mode(ViewMode::Mode2D);
            if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) app.set_view_mode(ViewMode::Mode25D);
            if (ImGui::IsKeyPressed(ImGuiKey_F3, false)) app.set_view_mode(ViewMode::Mode3D);
        }
        if (app.uses_spatial_viewport()) {
            const VoxelScene* vs = app.active_voxel_scene();
            if (ImGui::IsKeyPressed(ImGuiKey_R, false)) app.reset_voxel_camera(true);
            if (vs) {
                if (app.view_mode != ViewMode::Mode2D && ImGui::IsKeyPressed(ImGuiKey_1, false))
                    voxel_camera_set_preset(*vs, app.voxel_cam, VoxelViewPreset::Iso);
                if (ImGui::IsKeyPressed(ImGuiKey_2, false))
                    voxel_camera_set_preset(*vs, app.voxel_cam, VoxelViewPreset::Front);
                if (ImGui::IsKeyPressed(ImGuiKey_3, false))
                    voxel_camera_set_preset(*vs, app.voxel_cam, VoxelViewPreset::Back);
                if (ImGui::IsKeyPressed(ImGuiKey_4, false))
                    voxel_camera_set_preset(*vs, app.voxel_cam, VoxelViewPreset::Left);
                if (ImGui::IsKeyPressed(ImGuiKey_5, false))
                    voxel_camera_set_preset(*vs, app.voxel_cam, VoxelViewPreset::Right);
                if (ImGui::IsKeyPressed(ImGuiKey_6, false))
                    voxel_camera_set_preset(*vs, app.voxel_cam, VoxelViewPreset::Top);
            }
            if (app.frame_count() > 1 && ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
                app.playing = !app.playing;
                app.play_accum = 0.0;
            }
        }
    }

    const bool show_frames = app.frame_count() > 1;
    const bool single_fs   = (app.frame_count() <= 1) && (app.doc.layers.size() <= 1);
    const bool show_layers = !app.doc.layers.empty() && !single_fs;

    const float frames_h = kFramesHeight * s;
    const float status_h = kStatusHeight * s;
    const float splitter_w = 5.0f * s;
    const float min_panel_w = 140.0f * s;
    const float min_preview_w = 120.0f * s;
    const int n_split = (app.show_list_panel ? 1 : 0) + (app.show_info_panel ? 1 : 0);

    if (app.list_panel_width <= 0.0f) app.list_panel_width = kListWidth * s;
    if (app.info_panel_width <= 0.0f) app.info_panel_width = kInfoWidth * s;
    const float main_w = ImGui::GetContentRegionAvail().x;
    auto clamp_panel_w = [&](float w, bool other_visible) {
        const float mx = main_w - min_preview_w - splitter_w * (float)n_split -
                         (other_visible ? min_panel_w : 0.0f);
        return std::clamp(w, min_panel_w, std::max(min_panel_w, mx));
    };
    const float list_w = app.show_list_panel
        ? clamp_panel_w(app.list_panel_width, app.show_info_panel) : 0.0f;
    const float info_w = app.show_info_panel
        ? clamp_panel_w(app.info_panel_width, app.show_list_panel) : 0.0f;
    if (app.show_list_panel) app.list_panel_width = list_w;
    if (app.show_info_panel) app.info_panel_width = info_w;
    const float preview_w = std::max(
        min_preview_w, main_w - (app.show_list_panel ? list_w + splitter_w : 0.0f)
                              - (app.show_info_panel ? info_w + splitter_w : 0.0f));
    const float reserve_below = (show_frames ? frames_h : 0.0f) + status_h;

    ImGui::BeginChild("main", ImVec2(0, -reserve_below), false, ImGuiWindowFlags_NoScrollbar);
    const float row_h = ImGui::GetContentRegionAvail().y;

    // ---- Left sidebar: file list --------------------------------------------
    if (app.show_list_panel) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::ColorConvertU32ToFloat4(c.panel_bg));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * s, 10.0f * s));
        ImGui::BeginChild("list", ImVec2(list_w, row_h), ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        // Search box with vector magnifying glass and clear button.
        {
            const float box_h = 30.0f * s;
            const float box_w = ImGui::GetContentRegionAvail().x;
            const ImVec2 b0 = ImGui::GetCursorScreenPos();
            const ImVec2 b1(b0.x + box_w, b0.y + box_h);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(b0, b1,
                              ImGui::GetColorU32(ImGuiCol_FrameBg), 6.0f * s);
            dl->AddRect(b0, b1, c.divider, 6.0f * s, 0, 1.0f);

            const ImVec2 ic(b0.x + 13.0f * s, b0.y + box_h * 0.5f - 1.0f * s);
            dl->AddCircle(ic, 4.2f * s, c.text_muted, 16, std::max(1.2f, 1.3f * s));
            dl->AddLine(ImVec2(ic.x + 3.0f * s, ic.y + 3.0f * s),
                        ImVec2(ic.x + 6.2f * s, ic.y + 6.2f * s), c.text_muted,
                        std::max(1.2f, 1.3f * s));

            const bool has_q = (app.sibling_filter[0] != '\0');
            const float left_pad = 24.0f * s;
            const float right_pad = has_q ? 24.0f * s : 6.0f * s;
            ImGui::SetCursorScreenPos(ImVec2(b0.x + left_pad,
                                             b0.y + (box_h - ImGui::GetFrameHeight()) * 0.5f));
            ImGui::SetNextItemWidth(std::max(20.0f, box_w - left_pad - right_pad));
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0, 0, 0, 0));
            ImGui::InputTextWithHint("##list_search", tr(Str::SearchPlaceholder),
                                     app.sibling_filter, sizeof(app.sibling_filter));
            ImGui::PopStyleColor(3);

            if (has_q) {
                ImGui::SetCursorScreenPos(ImVec2(b1.x - 22.0f * s, b0.y + (box_h - 18.0f * s) * 0.5f));
                if (ImGui::InvisibleButton("##clear_q", ImVec2(18.0f * s, 18.0f * s)))
                    app.sibling_filter[0] = '\0';
                const bool hov = ImGui::IsItemHovered();
                if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                const ImVec2 cc(b1.x - 13.0f * s, b0.y + box_h * 0.5f);
                const float r = 3.5f * s;
                const ImU32 xc = hov ? c.text_primary : c.text_muted;
                dl->AddLine(ImVec2(cc.x - r, cc.y - r), ImVec2(cc.x + r, cc.y + r), xc, 1.4f * s);
                dl->AddLine(ImVec2(cc.x + r, cc.y - r), ImVec2(cc.x - r, cc.y + r), xc, 1.4f * s);
            }
            ImGui::SetCursorScreenPos(ImVec2(b0.x, b1.y + 10.0f * s));
        }

        // Inner scroll region for sibling rows.
        ImGui::BeginChild("list_rows", ImVec2(0, 0), false,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        if (ImGui::IsWindowHovered() && !ImGui::IsAnyItemActive()) {
            if (float w = ImGui::GetIO().MouseWheel; w != 0.0f)
                ImGui::SetScrollY(ImGui::GetScrollY() - w * 56.0f * s);
        }

        const auto& sibs = app.sibling_pxb();
        const auto& filtered = filtered_siblings(app);
        if (filtered.empty()) {
            ImGui::TextColored(c.text_muted_vec, "%s", tr(Str::ListEmpty));
        } else {
            const float thumb = 44.0f * s;
            const float pad_x = 6.0f * s, pad_y = 6.0f * s;
            const float thumb_gap = 10.0f * s;
            const float row_gap = 4.0f * s;
            const float card_h = thumb + pad_y * 2.0f;
            const float item_h = card_h + row_gap;
            const float line_h = ImGui::GetTextLineHeight();
            const float meta_fs = ImGui::GetFontSize() * 0.78f;
            const float meta_h = meta_fs;
            ImDrawList* dl = ImGui::GetWindowDrawList();

            static uint64_t s_rows_ver = UINT64_MAX;
            static std::vector<RowCache> s_rows;
            if (s_rows_ver != app.siblings_version()) {
                s_rows_ver = app.siblings_version();
                s_rows.assign(sibs.size(), {});
            } else if (s_rows.size() != sibs.size()) {
                s_rows.resize(sibs.size());
            }

            const std::string cur_name = path_filename(app.current_path);
            int last_end = 0;
            ImGuiListClipper clipper;
            clipper.Begin((int)filtered.size(), item_h);
            while (clipper.Step()) {
                last_end = std::max(last_end, clipper.DisplayEnd);
                for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                    size_t i = filtered[row];
                    const std::string& p = sibs[i];
                    // Compare by filename so '\\' vs '/' launch paths match.
                    const bool cur = !cur_name.empty() && path_filename(p) == cur_name;
                    RowCache& rc = s_rows[i];

                    int tex_key = -1;
                    const RgbaImage* ti = nullptr;
                    std::shared_ptr<CachedMeta> cm;
                    if (cur && !app.doc.thumbnail.empty()) {
                        ti = &app.doc.thumbnail;
                        tex_key = App::kDocThumbTexKey;
                    } else {
                        cm = app.sibling_meta(p);
                        if (cm) { ti = &cm->thumb; tex_key = cm->gl_tex_key; }
                    }
                    void* tex = (ti && !ti->empty()) ? renderer.texture_for(*ti, tex_key) : nullptr;
                    if (tex && cm && !cm->thumb.pixels.empty()) cm->thumb.pixels.clear();

                    const ImVec2 rpos = ImGui::GetCursorPos();
                    const float card_w = ImGui::GetContentRegionAvail().x;
                    ImGui::PushID((int)i);
                    const bool clicked = ImGui::InvisibleButton("##row", ImVec2(card_w, card_h));
                    const bool hov = ImGui::IsItemHovered();
                    if (hov) {
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        ImGui::SetTooltip("%s", p.c_str());
                    }
                    if (clicked && !cur) app.load_file(p);
                    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
                    ImGui::PopID();

                    if (cur) {
                        dl->AddRectFilled(mn, mx, c.accent_tint, 7.0f * s);
                        dl->AddRect(mn, mx, c.accent, 7.0f * s, 0, 1.0f);
                    } else if (hov) {
                        dl->AddRectFilled(mn, mx, c.card_hover, 7.0f * s);
                    }

                    // 44x44 thumbnail over checkerboard with crisp frame.
                    const ImVec2 tp0(mn.x + pad_x, mn.y + pad_y);
                    const ImVec2 tp1(tp0.x + thumb, tp0.y + thumb);
                    draw_checker(dl, renderer, dark, tp0, tp1, 5.0f * s);
                    if (tex) {
                        const float k = std::min(thumb / (float)ti->width, thumb / (float)ti->height);
                        const ImVec2 isz((float)ti->width * k, (float)ti->height * k);
                        const ImVec2 ip0(tp0.x + (thumb - isz.x) * 0.5f,
                                         tp0.y + (thumb - isz.y) * 0.5f);
                        dl->AddImage(tex, ip0, ImVec2(ip0.x + isz.x, ip0.y + isz.y));
                    }
                    dl->AddRect(tp0, tp1, c.img_frame, 0.0f, 0, 1.0f);

                    const float tx = rpos.x + pad_x + thumb + thumb_gap;
                    const float text_w = std::max(20.0f, card_w - (pad_x * 2.0f + thumb + thumb_gap));
                    if (rc.disp_name.empty() || fabsf(rc.name_w - text_w) > 0.5f ||
                        fabsf(rc.name_lh - line_h) > 0.5f) {
                        rc.disp_name = clamp_wrapped(path_filename(p), text_w, line_h, 2);
                        rc.name_w = text_w;
                        rc.name_lh = line_h;
                    }
                    const ImVec2 name_sz = ImGui::CalcTextSize(rc.disp_name.c_str(), nullptr, false, text_w);
                    const float block_h = name_sz.y + 3.0f * s + meta_h;
                    const float ty = rpos.y + std::max(pad_y, (card_h - block_h) * 0.5f);
                    ImGui::SetCursorPos(ImVec2(tx, ty));
                    ImGui::PushTextWrapPos(tx + text_w);
                    ImGui::TextColored(c.text_primary_vec, "%s", rc.disp_name.c_str());
                    ImGui::PopTextWrapPos();

                    // Reuse CachedMeta's size/mtime when available to avoid per-frame OS stat.
                    uint64_t fsize = 0;
                    int64_t fmtime_ns = 0;
                    bool have_stat = false;
                    if (cm && (cm->file_size > 0 || cm->mtime_ns != 0)) {
                        fsize = cm->file_size;
                        fmtime_ns = cm->mtime_ns;
                        have_stat = true;
                    } else if (rc.has_meta) {
                        fsize = rc.size;
                        fmtime_ns = rc.mtime_ns;
                        have_stat = true;
                    } else {
                        have_stat = file_stat(p, &fmtime_ns, &fsize);
                    }
                    if (have_stat && (!rc.has_meta || rc.size != fsize || rc.mtime_ns != fmtime_ns)) {
                        rc.size = fsize;
                        rc.mtime_ns = fmtime_ns;
                        rc.meta_str = format_bytes(fsize) + " | " +
                                      format_mtime(fmtime_ns / 1000000000);
                        rc.has_meta = true;
                    }
                    if (rc.has_meta) {
                        dl->AddText(ImGui::GetFont(), meta_fs,
                                    ImVec2(tp1.x + thumb_gap,
                                           mn.y + std::max(pad_y, (card_h - block_h) * 0.5f) +
                                               name_sz.y + 3.0f * s),
                                    c.text_muted, rc.meta_str.c_str());
                    }

                    ImGui::SetCursorPos(ImVec2(rpos.x, rpos.y + item_h));
                }
            }
            clipper.End();

            // Warm up to 4 rows ahead for smoother scrolling without decoding the whole folder.
            const size_t look_start = (size_t)std::max(0, last_end);
            const size_t look_end = std::min(filtered.size(), look_start + 4);
            for (size_t k = look_start; k < look_end; ++k)
                app.sibling_meta(sibs[filtered[k]]);
        }
        ImGui::EndChild();   // list_rows
        ImGui::EndChild();   // list
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();

        if (float dx = panel_splitter("##split_list", row_h, c); dx != 0.0f)
            app.list_panel_width = clamp_panel_w(app.list_panel_width + dx, app.show_info_panel);
    }

    // ---- Center: edge-to-edge canvas ----------------------------------------
    // Explicit row_h: a 0-height child after SameLine + full-height button collapses in ImGui 1.91.
    ImGui::BeginChild("preview", ImVec2(preview_w, row_h), false,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    draw_image_view(app, renderer, dark, c);
    ImGui::EndChild();

    // ---- Right sidebar: info & layers ---------------------------------------
    if (app.show_info_panel) {
        if (float dx = panel_splitter("##split_info", row_h, c); dx != 0.0f)
            app.info_panel_width = clamp_panel_w(app.info_panel_width - dx, app.show_list_panel);

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::ColorConvertU32ToFloat4(c.panel_bg));
        ImGui::BeginChild("info_col", ImVec2(info_w, row_h), false, ImGuiWindowFlags_NoScrollbar);
        const float col_h = ImGui::GetContentRegionAvail().y;
        const float want_layer_h = (app.doc.layers.size() > 3)
            ? std::min(196.0f * s, col_h * 0.42f)
            : std::min(126.0f * s, col_h * 0.30f);
        const float layer_h = show_layers ? want_layer_h : 0.0f;
        const float info_h = show_layers ? std::max(120.0f * s, col_h - layer_h - 1.0f) : col_h;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * s, 10.0f * s));
        ImGui::BeginChild("info", ImVec2(info_w, info_h), ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        if (ImGui::IsWindowHovered() && !ImGui::IsAnyItemActive()) {
            if (float w = ImGui::GetIO().MouseWheel; w != 0.0f)
                ImGui::SetScrollY(ImGui::GetScrollY() - w * 40.0f * s);
        }
        ImGui::TextColored(c.text_primary_vec, "%s", tr(Str::PanelInfo));
        ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
        draw_metadata_panel(app, c);
        ImGui::EndChild();
        ImGui::PopStyleVar();

        if (show_layers) {
            const ImVec2 lp = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddLine(lp, ImVec2(lp.x + info_w, lp.y), c.divider, 1.0f);
            ImGui::Dummy(ImVec2(info_w, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * s, 10.0f * s));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f * s, 5.0f * s));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.0f * s, 3.0f * s));
            ImGui::BeginChild("layers", ImVec2(info_w, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            if (ImGui::IsWindowHovered() && !ImGui::IsAnyItemActive()) {
                if (float w = ImGui::GetIO().MouseWheel; w != 0.0f)
                    ImGui::SetScrollY(ImGui::GetScrollY() - w * 40.0f * s);
            }
            ImGui::TextColored(c.text_primary_vec, "%s", tr(Str::PanelLayers));
            ImGui::Dummy(ImVec2(0.0f, 4.0f * s));
            draw_layer_panel(app, c);
            ImGui::EndChild();
            ImGui::PopStyleVar(3);
        }
        ImGui::EndChild();   // info_col
        ImGui::PopStyleColor();
    }

    ImGui::EndChild();   // main

    // ---- Bottom dock: playback + filmstrip ----------------------------------
    if (show_frames) {
        const ImVec2 fp = ImGui::GetCursorScreenPos();
        const float fw = ImGui::GetContentRegionAvail().x;
        ImGui::GetWindowDrawList()->AddLine(fp, ImVec2(fp.x + fw, fp.y), c.divider, 1.0f);

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::ColorConvertU32ToFloat4(c.panel_bg));
        ImGui::BeginChild("frames", ImVec2(0, frames_h), false, ImGuiWindowFlags_NoScrollbar);

        ImGui::SetCursorPos(ImVec2(12.0f * s, 8.0f * s));
        draw_playback(app, c);

        ImGui::SetCursorPos(ImVec2(0.0f, 41.0f * s));
        const ImVec2 sp = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddLine(sp, ImVec2(sp.x + fw, sp.y), c.divider, 1.0f);

        ImGui::SetCursorPos(ImVec2(12.0f * s, 49.0f * s));
        ImGui::BeginChild("strip_wrap", ImVec2(fw - 24.0f * s, frames_h - 57.0f * s),
                          false, ImGuiWindowFlags_NoScrollbar);
        draw_filmstrip(app, renderer, dark, c);
        ImGui::EndChild();

        ImGui::EndChild();   // frames
        ImGui::PopStyleColor();
    }

    // ---- Bottom status bar --------------------------------------------------
    {
        const ImVec2 sp = ImGui::GetCursorScreenPos();
        const float sw = ImGui::GetContentRegionAvail().x;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(sp, ImVec2(sp.x + sw, sp.y + status_h), c.bar_bg);
        dl->AddLine(sp, ImVec2(sp.x + sw, sp.y), c.divider, 1.0f);

        const float fs = ImGui::GetFontSize() * 0.84f;
        const float ty = sp.y + (status_h - fs) * 0.5f;
        float right_limit = sp.x + sw - 12.0f * s;
        if (app.mem_working_mb > 0) {
            char right_txt[160], cache_txt[96];
            snprintf(cache_txt, sizeof(cache_txt), tr(Str::StatusBarCacheFmt),
                     app.meta_cache().size(), app.meta_cache().cap(),
                     app.meta_cache().mem_bytes() / (1024 * 1024));
            snprintf(right_txt, sizeof(right_txt), "%s   |   WS %d MB | PV %d MB",
                     cache_txt, app.mem_working_mb, app.mem_private_mb);
            const ImVec2 rsz = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, right_txt);
            const float rx = std::max(sp.x + 12.0f * s, sp.x + sw - rsz.x - 12.0f * s);
            dl->AddText(ImGui::GetFont(), fs, ImVec2(rx, ty), c.text_muted, right_txt);
            right_limit = rx - 16.0f * s;
        }
        const char* status_txt = app.status_msg.empty() ? tr(Str::StatusReady)
                                                        : app.status_msg.c_str();
        const ImU32 status_col = app.status_msg.empty() ? c.text_muted : c.text_primary;
        dl->PushClipRect(ImVec2(sp.x + 12.0f * s, sp.y),
                         ImVec2(std::max(sp.x + 12.0f * s, right_limit), sp.y + status_h), true);
        dl->AddText(ImGui::GetFont(), fs, ImVec2(sp.x + 12.0f * s, ty), status_col, status_txt);
        dl->PopClipRect();
        ImGui::Dummy(ImVec2(sw, status_h));
    }

    ImGui::End();   // main_root
    ImGui::PopStyleVar(2);

#ifndef _WIN32
    if (app.show_about) {
        const float sc = ui_scale();
        ImGui::SetNextWindowSize(ImVec2(380.0f * sc, 0), ImGuiCond_Appearing);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(),
                                ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (ImGui::Begin("about_window", &app.show_about,
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoResize |
                         ImGuiWindowFlags_NoCollapse)) {
            const RgbaImage& ic = about_icon_image();
            if (!ic.empty()) {
                ImGui::Image(renderer.texture_for(ic, 0xC001), ImVec2(64.0f * sc, 64.0f * sc));
                ImGui::SameLine();
            }
            ImGui::BeginGroup();
            ImGui::TextUnformatted(kAppName);
            ImGui::Separator();
            char line[160];
            snprintf(line, sizeof(line), tr(Str::AboutVersionFmt), kAppVersion);
            ImGui::TextUnformatted(line);
            ImGui::TextUnformatted(tr(Str::AboutPowered));
            snprintf(line, sizeof(line), tr(Str::AboutBuildFmt), __DATE__);
            ImGui::TextDisabled("%s", line);
            ImGui::EndGroup();
            ImGui::Spacing();
            ImGui::TextWrapped("%s: %s", tr(Str::AboutHomepage), kHomepage);
            if (ImGui::Button(tr(Str::AboutOpenHomepage))) SDL_OpenURL(kHomepage);
            ImGui::Spacing();
            ImGui::TextWrapped("%s: %s", tr(Str::AboutCopyright), kAppCopyright);
            ImGui::TextWrapped("%s: %s", tr(Str::AboutAuthor), kAppAuthor);
            ImGui::TextWrapped("%s: %s", tr(Str::AboutLicense), tr(Str::LicenseValue));
            ImGui::Spacing();
            if (ImGui::Button(tr(Str::AboutClose))) app.show_about = false;
        }
        ImGui::End();
    }
#endif
}

void save_view_settings(const App& app) {
    if (!app.view_config_applied) return;
    const float s = ui_scale();
    ViewConfig cfg;
    cfg.show_list    = app.show_list_panel;
    cfg.show_info    = app.show_info_panel;
    cfg.show_minimap = app.show_minimap;
    cfg.list_w = app.list_panel_width / s;
    cfg.info_w = app.info_panel_width / s;
    cfg.map_ox = app.minimap_off_x / s;
    cfg.map_oy = app.minimap_off_y / s;
    cfg.theme  = (int)app.theme_mode;
    save_view_config(cfg);
}

} // namespace pxb
