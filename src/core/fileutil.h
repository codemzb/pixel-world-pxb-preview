// fileutil.h - UTF-8-safe filesystem and path helpers.
// On MinGW-w64, narrow std::ifstream/std::filesystem use the ANSI "C" locale
// and mangle non-ASCII paths; always go through read_file_bytes()/path_exists()
// (which convert UTF-8 -> UTF-16 and call Win32 wide APIs on Windows).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pxb {

struct FileEntry {
    std::string name;
    bool is_dir = false;
    uint64_t size = 0;
};

std::vector<FileEntry> list_directory(const std::string& path);

std::string path_join(const std::string& a, const std::string& b);
std::string path_filename(const std::string& path);
std::string path_parent(const std::string& path);
std::string path_extension(const std::string& path);   // includes leading '.', lower-cased
bool path_exists(const std::string& path);
bool is_pxb_file(const std::string& name);

bool file_stat(const std::string& path, int64_t* mtime_ns, uint64_t* size);

// Current executable path / directory (UTF-8). Empty on failure / non-Windows.
std::string exe_path();
std::string exe_dir();

#ifdef _WIN32
std::wstring utf8_to_wide(const std::string& u8);
std::string wide_to_utf8(const std::wstring& w);
#endif

std::vector<uint8_t> read_file_bytes(const std::string& path, std::string* err = nullptr);

} // namespace pxb
