// settings.cpp - portable-first key=value view config (UTF-8-safe file IO).
#include "settings.h"
#include "fileutil.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace pxb {
namespace {

std::string user_config_dir() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH];
    UINT n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return {};
    return path_join(wide_to_utf8(std::wstring(buf, n)), "PXB Preview");
#else
    if (const char* xdg = getenv("XDG_CONFIG_HOME"); xdg && *xdg)
        return path_join(xdg, "pxb-preview");
    if (const char* home = getenv("HOME"); home && *home)
        return path_join(path_join(home, ".config"), "pxb-preview");
    return {};
#endif
}

std::string join_cfg(const std::string& dir) {
    return dir.empty() ? std::string() : path_join(dir, "config.ini");
}

FILE* open_utf8(const std::string& path, const char* mode) {
#ifdef _WIN32
    wchar_t wmode[8] = {};
    for (int i = 0; mode[i] && i < 7; ++i) wmode[i] = (wchar_t)mode[i];
    return _wfopen(utf8_to_wide(path).c_str(), wmode);
#else
    return fopen(path.c_str(), mode);
#endif
}

std::string trim(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}

bool parse_bool(const std::string& v, bool def) {
    if (v == "1" || v == "true" || v == "on" || v == "yes") return true;
    if (v == "0" || v == "false" || v == "off" || v == "no") return false;
    return def;
}

} // namespace

ViewConfig load_view_config() {
    ViewConfig c;
    const std::string paths[2] = { join_cfg(exe_dir()), join_cfg(user_config_dir()) };
    for (const std::string& path : paths) {
        if (path.empty() || !path_exists(path)) continue;
        std::vector<uint8_t> bytes = read_file_bytes(path);
        if (bytes.empty()) continue;
        std::string text(bytes.begin(), bytes.end());
        for (size_t pos = 0; pos < text.size();) {
            size_t eol = text.find('\n', pos);
            std::string line = trim(text.substr(pos, eol == std::string::npos
                                                      ? std::string::npos : eol - pos));
            pos = (eol == std::string::npos) ? text.size() : eol + 1;
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = trim(line.substr(0, eq));
            std::string v = trim(line.substr(eq + 1));
            if      (k == "show_list")    c.show_list    = parse_bool(v, c.show_list);
            else if (k == "show_info")    c.show_info    = parse_bool(v, c.show_info);
            else if (k == "show_minimap") c.show_minimap = parse_bool(v, c.show_minimap);
            else if (k == "list_w")       c.list_w = (float)atof(v.c_str());
            else if (k == "info_w")       c.info_w = (float)atof(v.c_str());
            else if (k == "map_ox")       c.map_ox = (float)atof(v.c_str());
            else if (k == "map_oy")       c.map_oy = (float)atof(v.c_str());
            else if (k == "theme")        c.theme  = v.empty() ? c.theme : atoi(v.c_str());
        }
        c.valid = true;
        break;
    }
    return c;
}

void save_view_config(const ViewConfig& c) {
    const std::string exe_cfg = join_cfg(exe_dir());
    const std::string user_dir = user_config_dir();
    const std::string user_cfg = join_cfg(user_dir);
    const std::string* target = &exe_cfg;

    // Prefer exe dir (portable); fall back to per-user dir if unwritable.
    if (FILE* probe = exe_cfg.empty() ? nullptr : open_utf8(exe_cfg, "ab")) {
        fclose(probe);
    } else {
        if (!user_dir.empty()) {
#ifdef _WIN32
            CreateDirectoryW(utf8_to_wide(user_dir).c_str(), nullptr);
#else
            mkdir(user_dir.c_str(), 0755);
#endif
        }
        target = &user_cfg;
    }
    if (target->empty()) return;
    FILE* f = open_utf8(*target, "w");
    if (!f) return;
    fprintf(f, "[view]\nshow_list=%d\nshow_info=%d\nshow_minimap=%d\n"
               "list_w=%.1f\ninfo_w=%.1f\nmap_ox=%.1f\nmap_oy=%.1f\ntheme=%d\n",
            c.show_list ? 1 : 0, c.show_info ? 1 : 0, c.show_minimap ? 1 : 0,
            c.list_w, c.info_w, c.map_ox, c.map_oy, c.theme);
    fclose(f);
}

} // namespace pxb
