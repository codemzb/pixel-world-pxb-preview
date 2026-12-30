// main.cpp - entry point and headless Windows --register/--unregister mode.
#ifdef _WIN32
#define _WIN32_WINNT 0x0601
#endif

#include "app.h"
#include "fileutil.h"
#include "regutil.h"
#include "renderer.h"
#include "ui.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#include <shellapi.h>
#else
#include <csignal>
#endif

namespace {

FILE* g_log = nullptr;
std::string g_log_path;

FILE* open_log_file(const std::string& path) {
#ifdef _WIN32
    std::wstring w = pxb::utf8_to_wide(path);
    return w.empty() ? nullptr : _wfopen(w.c_str(), L"w");
#else
    return fopen(path.c_str(), "w");
#endif
}

void log_open() {
    if (g_log) return;
#ifdef _WIN32
    std::string dir = pxb::exe_dir();
    if (!dir.empty()) {
        std::string p = pxb::path_join(dir, "pxb-preview.log");
        if ((g_log = open_log_file(p))) g_log_path = std::move(p);
    }
    if (!g_log) {
        wchar_t tmp[MAX_PATH];
        DWORD n = GetTempPathW(MAX_PATH, tmp);
        if (n > 0 && n < MAX_PATH) {
            std::string p = pxb::path_join(pxb::wide_to_utf8(std::wstring(tmp, n)),
                                           "pxb-preview.log");
            if ((g_log = open_log_file(p))) g_log_path = std::move(p);
        }
    }
#else
    g_log_path = "pxb-preview.log";
    g_log = open_log_file(g_log_path);
#endif
    if (!g_log) return;

    time_t t = time(nullptr);
    struct tm tm_buf;
#ifdef _WIN32
    localtime_s(&tm_buf, &t);
#else
    localtime_r(&t, &tm_buf);
#endif
    char ts[32];
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_buf);
    fprintf(g_log, "pxb-preview log opened at %s\nlog path: %s\n", ts, g_log_path.c_str());
#ifdef _WIN32
    fprintf(g_log, "cmdline: %s\n", GetCommandLineA());
    OSVERSIONINFOW vi = {};
    vi.dwOSVersionInfoSize = sizeof(vi);
    if (GetVersionExW(&vi))
        fprintf(g_log, "windows: %lu.%lu build %lu\n",
                vi.dwMajorVersion, vi.dwMinorVersion, vi.dwBuildNumber);
    std::string dbg = "[pxb-preview] log opened: " + g_log_path + "\n";
    OutputDebugStringA(dbg.c_str());
#endif
    fflush(g_log);
}

void log_close() {
    if (g_log) { fclose(g_log); g_log = nullptr; }
}

void log_msg(const char* tag, const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (g_log) { fprintf(g_log, "[%s] %s\n", tag, buf); fflush(g_log); }
#ifdef _WIN32
    char dbg[1100];
    snprintf(dbg, sizeof(dbg), "[pxb-preview][%s] %s\n", tag, buf);
    OutputDebugStringA(dbg);
#else
    fprintf(stderr, "[pxb-preview][%s] %s\n", tag, buf);
#endif
}

std::string log_path_str() {
    return g_log_path.empty() ? std::string("(log open failed)") : g_log_path;
}

#ifdef _WIN32
// Re-acquire argv as UTF-8 because narrow argv uses the ANSI code page.
std::vector<std::string> utf8_argv() {
    int argc = 0;
    wchar_t** wargv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> out;
    out.reserve(argc);
    for (int i = 0; i < argc; ++i) out.push_back(pxb::wide_to_utf8(wargv[i]));
    if (wargv) LocalFree(wargv);
    return out;
}

LONG WINAPI crash_handler(EXCEPTION_POINTERS* ep) {
    log_open();
    DWORD code = ep ? ep->ExceptionRecord->ExceptionCode : 0;
    void* addr = ep ? (void*)ep->ExceptionRecord->ExceptionAddress : nullptr;
    log_msg("FATAL", "[CRASH] code=0x%08lx addr=%p (unhandled exception)", code, addr);
    log_close();
    return EXCEPTION_EXECUTE_HANDLER;
}
#else
void crash_handler(int sig) {
    log_msg("FATAL", "signal %d (unhandled crash)", sig);
    log_close();
    _Exit(128 + sig);
}
#endif

} // namespace

int main(int argc, char** argv) {
    (void)argc; (void)argv;
#ifdef _WIN32
    std::vector<std::string> args = utf8_argv();
#else
    std::vector<std::string> args(argv, argv + argc);
#endif
    const int argc_u = (int)args.size();
    auto arg = [&](int i) -> const char* { return (i >= 0 && i < argc_u) ? args[i].c_str() : ""; };

    log_open();
#ifdef _WIN32
    SetUnhandledExceptionFilter(crash_handler);
#else
    for (int s : {SIGSEGV, SIGABRT, SIGILL, SIGFPE}) signal(s, crash_handler);
#endif
    log_msg("INFO", "main entered, argc=%d", argc_u);
    for (int i = 0; i < argc_u; ++i) log_msg("INFO", "argv[%d] = %s", i, args[i].c_str());

    // Headless file-association CLI (elevated UAC child; runs before SDL init).
    if (argc_u >= 2 && (args[1] == "--register" || args[1] == "--unregister")) {
#ifdef _WIN32
        const bool do_reg = (args[1] == "--register");
        std::string err;
        bool ok = do_reg ? pxb::register_pxb_association(err)
                         : pxb::unregister_pxb_association(err);
        // Hardcoded zh: UAC child has no GUI language state yet.
        const wchar_t* title = do_reg ? L"注册 .pxb 文件关联" : L"取消 .pxb 文件关联";
        std::wstring msg = ok
            ? (do_reg ? L"注册成功：双击 .pxb 将用 PXB Preview 打开，\n资源管理器可预览缩略图。"
                      : L"已取消注册。")
            : (L"操作失败：\n" + pxb::utf8_to_wide(err));
        log_msg("REG", "%s %s", args[1].c_str(), ok ? "OK" : ("FAILED: " + err).c_str());
        MessageBoxW(nullptr, msg.c_str(), title,
                    ok ? MB_OK | MB_ICONINFORMATION : MB_OK | MB_ICONERROR);
        log_close();
        return ok ? 0 : 1;
#else
        log_msg("WARN", "%s is Windows-only; use integrations/{linux,macos}", args[1].c_str());
        log_close();
        return 1;
#endif
    }

    pxb::App app;
    pxb::Renderer renderer;
    std::string err;
    if (!renderer.init(840, 540, "PXB Preview", err)) {
        log_msg("ERROR", "renderer.init failed: %s", err.c_str());
        std::string msg = "Failed to initialize renderer.\n\n" + err +
                          "\n\nA log was written to:\n" + log_path_str();
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "PXB Preview", msg.c_str(), nullptr);
        return 1;
    }
    log_msg("INFO", "renderer.init OK (840x540)");

    app.set_renderer(&renderer);
    app.on_document_loaded = [&renderer](pxb::PxbDocument& doc) {
        // Drop only document textures; keep sibling-list thumbnails intact.
        renderer.clear_document_textures();
        renderer.upload_document(doc);
    };
    renderer.on_drop_file = [&app](const std::string& p) { app.load_file(p); };

#ifdef _WIN32
    try {
#endif
        if (pxb::path_exists(arg(1)) && pxb::is_pxb_file(arg(1))) {
            log_msg("INFO", "auto-load file: %s", arg(1));
            bool ok = app.load_file(arg(1));
            log_msg("INFO", "load_file result: %s (status: %s)",
                    ok ? "OK" : "FAILED", app.status_msg.c_str());
        } else if (pxb::path_exists(arg(1))) {
            log_msg("INFO", "argv[1] is not a .pxb file; ignoring");
        }
#ifdef _WIN32
    } catch (const std::exception& e) {
        log_msg("ERROR", "load_file threw: %s", e.what());
    }
#endif

    int active_frames = 6;   // initial frames for config, theme, auto-fit, layout settle
    uint64_t last_prefetch_gen = app.prefetch_generation();
    Uint64 last = SDL_GetTicks();
    Uint64 last_mem_check = 0;

    for (;;) {
        const bool minimized = renderer.is_minimized();
        int wait_ms = 500;
        if (minimized) {
            wait_ms = 250;
        } else if (active_frames > 0) {
            wait_ms = 0;
        } else if (app.filmstrip_pending) {
            wait_ms = 16;
        } else if (renderer.any_item_active()) {
            wait_ms = 33;
        } else if (app.playing && app.frame_count() > 1) {
            const double frame_dur = app.effective_frame_duration_ms(app.current_frame) / 1000.0;
            const double remain = std::max(0.0, frame_dur - app.play_accum);
            wait_ms = std::clamp((int)ceil(remain * 1000.0), 1, 250);
        } else if (app.prefetch_active()) {
            wait_ms = 33;
        } else if (renderer.want_text_input()) {
            wait_ms = 250;
        }

        bool had_events = false;
        bool motion_only = false;
        if (!renderer.poll_events(wait_ms, had_events, motion_only)) break;

        Uint64 now = SDL_GetTicks();
        double dt = (double)(now - last) / 1000.0;
        last = now;
        if (dt > 0.25) dt = 0.25;

        if (minimized) continue;

        bool need_render = had_events || active_frames > 0 || app.filmstrip_pending ||
                           renderer.any_item_active();
        if (had_events) {
            if (motion_only && !renderer.any_mouse_down())
                active_frames = std::max(active_frames, 1);
            else
                active_frames = 3;
        }

        const int prev_frame = app.current_frame;
        app.tick(dt);
        if (app.current_frame != prev_frame) need_render = true;

        if (app.frame_cache_maintenance()) need_render = true;

        const uint64_t pgen = app.prefetch_generation();
        if (pgen != last_prefetch_gen) {
            last_prefetch_gen = pgen;
            need_render = true;
        }

        if (renderer.apply_theme(app.theme_mode)) need_render = true;
        if (renderer.want_text_input()) need_render = true;

#ifdef _WIN32
        if (last_mem_check == 0 || now - last_mem_check >= 2000) {
            last_mem_check = now;
            PROCESS_MEMORY_COUNTERS_EX pmc;
            if (GetProcessMemoryInfo(GetCurrentProcess(),
                                     reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc),
                                     sizeof(pmc))) {
                const int ws = (int)(pmc.WorkingSetSize / (1024 * 1024));
                const int pv = (int)(pmc.PrivateUsage / (1024 * 1024));
                if (ws != app.mem_working_mb || pv != app.mem_private_mb) {
                    app.mem_working_mb = ws;
                    app.mem_private_mb = pv;
                    need_render = true;
                }
            }
        }
#else
        (void)last_mem_check;
#endif

        if (!need_render) continue;

        renderer.begin_frame();
        pxb::render_ui(app, renderer);
        renderer.end_frame();
        if (active_frames > 0) --active_frames;
    }

    pxb::save_view_settings(app);
    log_msg("INFO", "main exit normally");
    log_close();
    return 0;
}
