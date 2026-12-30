// regutil.cpp - .pxb file-association management (Windows only).
// ProgID + open verb live under HKCU (no admin); COM thumbnail handler lives
// under HKLM via PxbThumbnailHandler.dll (best-effort when elevated).
#include "regutil.h"
#include "fileutil.h"
#include "i18n.h"
#include "pxb_reg_contract.h"

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#include <cstring>
#include <string>
#include <vector>

namespace pxb {
namespace {

constexpr wchar_t kClasses[] = L"Software\\Classes\\";
constexpr wchar_t kUserChoice[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.pxb\\UserChoice";

std::wstring ext_key_path()    { return std::wstring(kClasses) + PXB_EXT_W; }
std::wstring progid_key_path() { return std::wstring(kClasses) + PXB_PROGID_W; }
std::wstring verb_key_path()   { return progid_key_path() + L"\\shell\\open\\command"; }

bool read_reg_sz(HKEY root, const std::wstring& sub, const wchar_t* value,
                 std::wstring& out) {
    HKEY hk = nullptr;
    if (RegOpenKeyExW(root, sub.c_str(), 0, KEY_READ, &hk) != ERROR_SUCCESS)
        return false;
    wchar_t buf[1024];
    DWORD size = sizeof(buf), type = 0;
    LONG r = RegQueryValueExW(hk, value, nullptr, &type, (LPBYTE)buf, &size);
    RegCloseKey(hk);
    if (r != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ))
        return false;
    size_t chars = size / sizeof(wchar_t);
    if (chars == 0 || chars > 1024) return false;
    if (chars == 1024) {
        if (buf[1023] != L'\0') return false;
        chars = 1023;
    }
    buf[chars] = L'\0';
    out = buf;
    return true;
}

bool key_exists(HKEY root, const std::wstring& sub) {
    HKEY hk = nullptr;
    LONG r = RegOpenKeyExW(root, sub.c_str(), 0, KEY_READ, &hk);
    if (r == ERROR_SUCCESS) RegCloseKey(hk);
    return r == ERROR_SUCCESS;
}

void set_reg_sz(HKEY root, const std::wstring& sub, const wchar_t* value,
                const std::wstring& data) {
    HKEY hk = nullptr;
    if (RegCreateKeyExW(root, sub.c_str(), 0, nullptr, 0, KEY_SET_VALUE,
                        nullptr, &hk, nullptr) != ERROR_SUCCESS)
        return;
    RegSetValueExW(hk, value, 0, REG_SZ, (const BYTE*)data.c_str(),
                   (DWORD)((data.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(hk);
}

void delete_reg_tree(HKEY root, const std::wstring& sub) {
    RegDeleteTreeW(root, sub.c_str());
}

void refresh_explorer() {
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_FLUSHNOWAIT, nullptr, nullptr);
}

bool invoke_thumb_dll(const char* proc) {
    std::string dll = thumbnail_dll_path();
    if (dll.empty()) return true;
    HMODULE h = LoadLibraryW(utf8_to_wide(dll).c_str());
    if (!h) return true;
    auto fn = (HRESULT(WINAPI*)())GetProcAddress(h, proc);
    bool ok = fn && SUCCEEDED(fn());
    FreeLibrary(h);
    return ok;
}

} // namespace

RegState query_pxb_registration() {
    RegState st;
    std::wstring val;

    if (read_reg_sz(HKEY_CURRENT_USER, ext_key_path(), nullptr, val) &&
        val == PXB_PROGID_W)
        st.progid_registered = true;

    if (read_reg_sz(HKEY_CURRENT_USER, verb_key_path(), nullptr, val)) {
        st.open_verb_ok = true;
        std::string raw = wide_to_utf8(val);
        size_t q1 = raw.find('"');
        if (q1 != std::string::npos) {
            size_t q2 = raw.find('"', q1 + 1);
            st.exe_path = (q2 != std::string::npos) ? raw.substr(q1 + 1, q2 - q1 - 1)
                                                    : raw.substr(q1 + 1);
        } else {
            st.exe_path = raw;
        }
    }

    std::wstring clsid_key = std::wstring(kClasses) + L"CLSID\\" +
                             PXB_CLSID_STR_W + L"\\InprocServer32";
    if (read_reg_sz(HKEY_LOCAL_MACHINE, clsid_key, nullptr, val))
        st.clsid_ok = true;

    std::wstring lm_cmd;
    if (read_reg_sz(HKEY_LOCAL_MACHINE, verb_key_path(), nullptr, lm_cmd)) {
        std::wstring self_dir = utf8_to_wide(exe_dir());
        if (!self_dir.empty() && lm_cmd.find(self_dir + L"\\") == 0)
            st.hklm_open_verb = true;
    }

    st.userchoice_override = key_exists(HKEY_CURRENT_USER, kUserChoice);
    return st;
}

std::string thumbnail_dll_path() {
    std::string cur = exe_dir();
    if (cur.empty()) return {};

    std::vector<std::string> candidates = {
        cur + "\\PxbThumbnailHandler.dll",
        cur + "\\build_thumb\\PxbThumbnailHandler.dll",
    };
    for (int i = 0; i < 3; ++i) {
        size_t slash = cur.find_last_of("\\/");
        if (slash == std::string::npos) break;
        cur.resize(slash);
        candidates.push_back(cur + "\\build_thumb\\PxbThumbnailHandler.dll");
        candidates.push_back(cur + "\\PxbThumbnailHandler.dll");
    }
    for (const auto& c : candidates) {
        DWORD attr = GetFileAttributesW(utf8_to_wide(c).c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY))
            return c;
    }
    return {};
}

bool is_elevated() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    TOKEN_ELEVATION te;
    DWORD got = 0;
    BOOL ok = GetTokenInformation(tok, TokenElevation, &te, sizeof(te), &got);
    CloseHandle(tok);
    return ok && got == sizeof(te) && te.TokenIsElevated != 0;
}

bool register_pxb_association(std::string& err) {
    err.clear();
    const std::string self = exe_path();
    const std::wstring progid = progid_key_path();
    set_reg_sz(HKEY_CURRENT_USER, ext_key_path(), nullptr, PXB_PROGID_W);
    set_reg_sz(HKEY_CURRENT_USER, progid, nullptr, L"PXB Pixel Art");
    set_reg_sz(HKEY_CURRENT_USER, progid + L"\\shell\\open", nullptr, L"Open");
    set_reg_sz(HKEY_CURRENT_USER, verb_key_path(), nullptr,
               L"\"" + utf8_to_wide(self) + L"\" \"%1\"");
    delete_reg_tree(HKEY_CURRENT_USER, kUserChoice);

    bool thumb_ok = is_elevated() ? invoke_thumb_dll("DllRegisterServer") : true;

    RegState st = query_pxb_registration();
    if (!st.registered() || _stricmp(st.exe_path.c_str(), self.c_str()) != 0) {
        err = tr(Str::AssocRegNotEffective);
        return false;
    }
    if (!thumb_ok) err = tr(Str::AssocThumbAdminNote);
    refresh_explorer();
    return true;
}

bool unregister_pxb_association(std::string& err) {
    err.clear();
    const std::wstring ext_key = ext_key_path();
    const std::wstring progid_key = progid_key_path();
    delete_reg_tree(HKEY_CURRENT_USER, progid_key);
    std::wstring cur;
    if (read_reg_sz(HKEY_CURRENT_USER, ext_key, nullptr, cur) && cur == PXB_PROGID_W)
        delete_reg_tree(HKEY_CURRENT_USER, ext_key);
    delete_reg_tree(HKEY_CURRENT_USER, kUserChoice);

    if (is_elevated()) {
        invoke_thumb_dll("DllUnregisterServer");
        if (read_reg_sz(HKEY_LOCAL_MACHINE, ext_key, nullptr, cur) && cur == PXB_PROGID_W)
            delete_reg_tree(HKEY_LOCAL_MACHINE, ext_key);
        delete_reg_tree(HKEY_LOCAL_MACHINE, progid_key);
    }

    RegState st = query_pxb_registration();
    if (st.registered()) {
        err = tr(Str::AssocUnregNotEffective);
        return false;
    }
    if (st.hklm_open_verb)
        err = tr(is_elevated() ? Str::AssocHklmStillLingers : Str::AssocHklmNeedsAdmin);
    refresh_explorer();
    return true;
}

} // namespace pxb

#else // !_WIN32

namespace pxb {
RegState query_pxb_registration() { return {}; }
std::string thumbnail_dll_path() { return {}; }
bool is_elevated() { return false; }
bool register_pxb_association(std::string& err) { err = "not supported on this platform"; return false; }
bool unregister_pxb_association(std::string& err) { err = "not supported on this platform"; return false; }
} // namespace pxb

#endif // _WIN32
