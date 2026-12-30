// fileutil.cpp
#include "fileutil.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#ifdef _WIN32
#include <cwchar>
#include <windows.h>
#else
#include <chrono>
#include <fstream>
namespace fs = std::filesystem;
#endif

namespace pxb {

static std::string to_lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

#ifdef _WIN32
std::string wide_to_utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(),
                                  nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &out[0], len,
                        nullptr, nullptr);
    return out;
}

std::wstring utf8_to_wide(const std::string& u8) {
    if (u8.empty()) return {};
    int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, u8.c_str(),
                                   (int)u8.size(), nullptr, 0);
    if (wlen <= 0) return {};
    std::wstring w(wlen, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, u8.c_str(),
                        (int)u8.size(), &w[0], wlen);
    return w;
}
#endif

// ASCII '/' and '\\' never occur inside UTF-8 multibyte sequences.
static size_t last_sep(const std::string& s) {
    size_t p = s.find_last_of('/');
    size_t q = s.find_last_of('\\');
    if (q == std::string::npos) return p;
    if (p == std::string::npos || q > p) return q;
    return p;
}

std::string exe_path() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return {};
    return wide_to_utf8(std::wstring(buf, n));
#else
    return {};
#endif
}

std::string exe_dir() {
    std::string p = exe_path();
    size_t slash = last_sep(p);
    return (slash == std::string::npos) ? std::string() : p.substr(0, slash);
}

std::vector<FileEntry> list_directory(const std::string& path) {
    std::vector<FileEntry> dirs, files;
#ifdef _WIN32
    if (path.empty()) return dirs;
    std::wstring pattern = utf8_to_wide(path_join(path, "*"));
    if (pattern.empty()) return dirs;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return dirs;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
            continue;
        FileEntry e;
        e.name = wide_to_utf8(fd.cFileName);
        e.is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        e.size = e.is_dir ? 0
                          : (((uint64_t)fd.nFileSizeHigh << 32) | (uint64_t)fd.nFileSizeLow);
        (e.is_dir ? dirs : files).push_back(std::move(e));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    std::error_code ec;
    fs::path dirp = fs::u8path(path);
    for (const auto& it : fs::directory_iterator(dirp, ec)) {
        FileEntry e;
        e.name = it.path().filename().u8string();
        std::error_code ec2;
        e.is_dir = it.is_directory(ec2);
        e.size = e.is_dir ? 0 : (uint64_t)it.file_size(ec2);
        (e.is_dir ? dirs : files).push_back(std::move(e));
    }
#endif
    auto cmp = [](const FileEntry& a, const FileEntry& b) {
        return to_lower(a.name) < to_lower(b.name);
    };
    std::sort(dirs.begin(), dirs.end(), cmp);
    std::sort(files.begin(), files.end(), cmp);
    dirs.insert(dirs.end(), files.begin(), files.end());
    return dirs;
}

std::string path_join(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    std::string a2 = a;
    while (!a2.empty() && (a2.back() == '/' || a2.back() == '\\')) a2.pop_back();
    std::string b2 = b;
    while (!b2.empty() && (b2.front() == '/' || b2.front() == '\\')) b2.erase(0, 1);
    return a2 + "/" + b2;
}

std::string path_filename(const std::string& path) {
    size_t p = last_sep(path);
    return (p == std::string::npos) ? path : path.substr(p + 1);
}

std::string path_parent(const std::string& path) {
    size_t p = last_sep(path);
    if (p == std::string::npos) return ".";
    if (p == 0) return path.substr(0, 1);
    return path.substr(0, p);
}

std::string path_extension(const std::string& path) {
    std::string name = path_filename(path);
    size_t dot = name.find_last_of('.');
    return (dot == std::string::npos) ? "" : to_lower(name.substr(dot));
}

bool path_exists(const std::string& path) {
#ifdef _WIN32
    std::wstring w = utf8_to_wide(path);
    return !w.empty() && GetFileAttributesW(w.c_str()) != INVALID_FILE_ATTRIBUTES;
#else
    std::error_code ec;
    return fs::exists(fs::u8path(path), ec);
#endif
}

bool is_pxb_file(const std::string& name) {
    return path_extension(name) == ".pxb";
}

std::vector<uint8_t> read_file_bytes(const std::string& path, std::string* err) {
    std::vector<uint8_t> out;
#ifdef _WIN32
    std::wstring wpath = utf8_to_wide(path);
    if (wpath.empty()) {
        if (err) *err = "invalid UTF-8 path: " + path;
        return out;
    }
    HANDLE h = CreateFileW(wpath.c_str(), GENERIC_READ, FILE_SHARE_READ,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        if (err) *err = "cannot open file: " + path;
        return out;
    }
    LARGE_INTEGER sz;
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || sz.QuadPart > (1LL << 30)) {
        CloseHandle(h);
        if (err) *err = "file too large (>1GB)";
        return out;
    }
    out.resize((size_t)sz.QuadPart);
    DWORD got = 0;
    BOOL ok = ReadFile(h, out.data(), (DWORD)out.size(), &got, nullptr);
    CloseHandle(h);
    if (!ok || (size_t)got != out.size()) {
        if (err) *err = "short read: " + path;
        out.clear();
    }
#else
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        if (err) *err = "cannot open file: " + path;
        return out;
    }
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
#endif
    return out;
}

bool file_stat(const std::string& path, int64_t* mtime_ns, uint64_t* size) {
#ifdef _WIN32
    std::wstring w = utf8_to_wide(path);
    if (w.empty()) return false;
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(w.c_str(), GetFileExInfoStandard, &d)) return false;
    if (size) *size = ((uint64_t)d.nFileSizeHigh << 32) | (uint64_t)d.nFileSizeLow;
    if (mtime_ns) {
        // FILETIME (100ns since 1601) -> Unix epoch (1970).
        uint64_t ft = ((uint64_t)d.ftLastWriteTime.dwHighDateTime << 32) |
                      (uint64_t)d.ftLastWriteTime.dwLowDateTime;
        *mtime_ns = (int64_t)((ft - 116444736000000000ULL) * 100ULL);
    }
    return true;
#else
    std::error_code ec;
    auto p = fs::u8path(path);
    if (!fs::exists(p, ec)) return false;
    if (size) *size = (uint64_t)fs::file_size(p, ec);
    if (mtime_ns && !ec) {
        auto tt = fs::last_write_time(p, ec);
        if (!ec) {
            auto ns = std::chrono::time_point_cast<std::chrono::nanoseconds>(tt).time_since_epoch();
            *mtime_ns = ns.count();
        }
    }
    return true;
#endif
}

} // namespace pxb
