#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <objbase.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
#include <algorithm>

namespace keyvoke {

// Lightweight COM smart pointer
template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    explicit ComPtr(T* ptr) : ptr_(ptr) {}
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
    ComPtr(ComPtr&& other) noexcept : ptr_(other.ptr_) { other.ptr_ = nullptr; }
    ComPtr& operator=(ComPtr&& other) noexcept {
        if (this != &other) {
            Reset();
            ptr_ = other.ptr_;
            other.ptr_ = nullptr;
        }
        return *this;
    }
    ~ComPtr() { Reset(); }

    void Reset(T* p = nullptr) {
        if (ptr_) ptr_->Release();
        ptr_ = p;
    }
    T* Get() const { return ptr_; }
    T** Put() { Reset(); return &ptr_; }
    void** PutVoid() { Reset(); return reinterpret_cast<void**>(&ptr_); }
    T* operator->() const { return ptr_; }
    explicit operator bool() const { return ptr_ != nullptr; }

private:
    T* ptr_ = nullptr;
};

// UTF-8 <-> UTF-16 conversions
inline std::wstring Utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
    return out;
}

inline std::string WideToUtf8(std::wstring_view wide) {
    if (wide.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), len, nullptr, nullptr);
    return out;
}

// Fast ASCII / Unicode case-insensitive helpers
inline wchar_t ToLowerAscii(wchar_t c) {
    return (c >= L'A' && c <= L'Z') ? static_cast<wchar_t>(c + 32) : c;
}
inline wchar_t ToUpperAscii(wchar_t c) {
    return (c >= L'a' && c <= L'z') ? static_cast<wchar_t>(c - 32) : c;
}
inline bool IsAsciiLetter(wchar_t c) {
    return (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z');
}
inline bool IsWideSpace(wchar_t c) {
    return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == 0x3000 || c == 0x00A0;
}

inline std::wstring TrimWide(std::wstring_view s) {
    size_t start = 0;
    while (start < s.size() && IsWideSpace(s[start])) ++start;
    size_t end = s.size();
    while (end > start && IsWideSpace(s[end - 1])) --end;
    return std::wstring(s.substr(start, end - start));
}

inline std::wstring_view TrimWideView(std::wstring_view s) {
    size_t start = 0;
    while (start < s.size() && IsWideSpace(s[start])) ++start;
    size_t end = s.size();
    while (end > start && IsWideSpace(s[end - 1])) --end;
    return s.substr(start, end - start);
}

inline bool EqualsIgnoreCase(std::wstring_view a, std::wstring_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        wchar_t ca = ToLowerAscii(a[i]);
        wchar_t cb = ToLowerAscii(b[i]);
        if (ca != cb) {
            if (ca > 127 || cb > 127) {
                return CompareStringOrdinal(a.data(), static_cast<int>(a.size()),
                                            b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
            }
            return false;
        }
    }
    return true;
}

inline bool StartsWithIgnoreCase(std::wstring_view s, std::wstring_view prefix) {
    if (prefix.size() > s.size()) return false;
    return EqualsIgnoreCase(s.substr(0, prefix.size()), prefix);
}

inline bool EndsWithIgnoreCase(std::wstring_view s, std::wstring_view suffix) {
    if (suffix.size() > s.size()) return false;
    return EqualsIgnoreCase(s.substr(s.size() - suffix.size()), suffix);
}

inline int FindIgnoreCase(std::wstring_view haystack, std::wstring_view needle) {
    if (needle.empty()) return 0;
    if (needle.size() > haystack.size()) return -1;
    // Fast ASCII path
    bool allAscii = true;
    for (wchar_t c : needle) {
        if (c > 127) { allAscii = false; break; }
    }
    if (allAscii) {
        wchar_t first = ToLowerAscii(needle[0]);
        size_t limit = haystack.size() - needle.size();
        for (size_t i = 0; i <= limit; ++i) {
            if (ToLowerAscii(haystack[i]) == first) {
                bool ok = true;
                for (size_t j = 1; j < needle.size(); ++j) {
                    if (ToLowerAscii(haystack[i + j]) != ToLowerAscii(needle[j])) {
                        ok = false;
                        break;
                    }
                }
                if (ok) return static_cast<int>(i);
            }
        }
        return -1;
    }
    size_t limit = haystack.size() - needle.size();
    for (size_t i = 0; i <= limit; ++i) {
        if (CompareStringOrdinal(haystack.data() + i, static_cast<int>(needle.size()),
                                 needle.data(), static_cast<int>(needle.size()), TRUE) == CSTR_EQUAL) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

inline std::wstring ToLowerCopy(std::wstring_view s) {
    std::wstring out(s);
    for (wchar_t& c : out) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + 32);
    }
    return out;
}

// Lightweight integer-to-string helpers (avoid pulling in libc++ string.cpp + mingw_pformat/gdtoa)
inline std::wstring IntToWStr(int64_t v) {
    wchar_t buf[32];
    wchar_t* end = buf + 32;
    wchar_t* p = end;
    uint64_t u = (v < 0) ? (0ULL - static_cast<uint64_t>(v)) : static_cast<uint64_t>(v);
    do {
        *--p = static_cast<wchar_t>(L'0' + (u % 10));
        u /= 10;
    } while (u != 0);
    if (v < 0) *--p = L'-';
    return std::wstring(p, static_cast<size_t>(end - p));
}

inline std::wstring UIntToWStr(uint64_t u) {
    wchar_t buf[32];
    wchar_t* end = buf + 32;
    wchar_t* p = end;
    do {
        *--p = static_cast<wchar_t>(L'0' + (u % 10));
        u /= 10;
    } while (u != 0);
    return std::wstring(p, static_cast<size_t>(end - p));
}

inline std::string IntToStr(int64_t v) {
    char buf[32];
    char* end = buf + 32;
    char* p = end;
    uint64_t u = (v < 0) ? (0ULL - static_cast<uint64_t>(v)) : static_cast<uint64_t>(v);
    do {
        *--p = static_cast<char>('0' + (u % 10));
        u /= 10;
    } while (u != 0);
    if (v < 0) *--p = '-';
    return std::string(p, static_cast<size_t>(end - p));
}

inline std::string UIntToStr(uint64_t u) {
    char buf[32];
    char* end = buf + 32;
    char* p = end;
    do {
        *--p = static_cast<char>('0' + (u % 10));
        u /= 10;
    } while (u != 0);
    return std::string(p, static_cast<size_t>(end - p));
}

// Fast case-insensitive hash & equality for unordered_map<std::wstring, ...>
struct CaseInsensitiveHash {
    size_t operator()(std::wstring_view s) const noexcept {
        // FNV-1a 64-bit
        uint64_t h = 14695981039346656037ULL;
        for (wchar_t c : s) {
            wchar_t lc = (c >= L'A' && c <= L'Z') ? static_cast<wchar_t>(c + 32) : c;
            h ^= static_cast<uint64_t>(lc);
            h *= 1099511628211ULL;
        }
        return static_cast<size_t>(h);
    }
};

struct CaseInsensitiveEqual {
    bool operator()(std::wstring_view a, std::wstring_view b) const noexcept {
        return EqualsIgnoreCase(a, b);
    }
};

// Path utilities
inline const std::wstring& GetExePath() {
    static const std::wstring cached = []() {
        wchar_t buf[MAX_PATH * 4];
        DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
        return (len > 0) ? std::wstring(buf, len) : std::wstring();
    }();
    return cached;
}

// Lazy per-thread STA COM initialization (keeps tray-only startup free of COM/RPC threads)
inline bool& ThreadComInitFlag() {
    thread_local bool inited = false;
    return inited;
}

inline void EnsureComInitialized() {
    bool& inited = ThreadComInitFlag();
    if (!inited) {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (SUCCEEDED(hr)) inited = true;
    }
}

inline void UninitializeComIfNeeded() {
    bool& inited = ThreadComInitFlag();
    if (inited) {
        CoUninitialize();
        inited = false;
    }
}

// Hardened system DLL loader (prevents CWE-427 DLL search-order hijacking from app directory)
inline HMODULE LoadSystemLibrary(const wchar_t* dllName) {
    return LoadLibraryExW(dllName, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
}

// Safe null-terminated REG_SZ reader (prevents CWE-170 non-terminated registry reads)
inline bool ReadRegStringValue(HKEY hKey, const wchar_t* valueName, std::wstring& out) {
    out.clear();
    DWORD cb = 0;
    LSTATUS st = RegGetValueW(hKey, nullptr, valueName,
                              RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                              nullptr, nullptr, &cb);
    if (st != ERROR_SUCCESS || cb < sizeof(wchar_t) || cb > 65536) return false;
    std::wstring buf(cb / sizeof(wchar_t), L'\0');
    st = RegGetValueW(hKey, nullptr, valueName,
                      RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                      nullptr, buf.data(), &cb);
    if (st != ERROR_SUCCESS) return false;
    size_t len = wcsnlen(buf.c_str(), buf.size());
    buf.resize(len);
    out = std::move(buf);
    return true;
}

// Unified local file path validator (rejects UNC, URI schemes, traversal "..", control & illegal chars)
inline bool IsSafeLocalFilePath(std::wstring_view path) {
    std::wstring_view p = TrimWideView(path);
    if (p.empty() || p.size() > 1024) return false;
    if (p.size() >= 2 && ((p[0] == L'\\' && p[1] == L'\\') || (p[0] == L'/' && p[1] == L'/'))) return false;
    if (p.find(L"://") != std::wstring_view::npos) return false;
    if (p.size() < 3 || !IsAsciiLetter(p[0]) || p[1] != L':' || (p[2] != L'\\' && p[2] != L'/')) return false;
    for (size_t i = 0; i < p.size(); ++i) {
        wchar_t c = p[i];
        if (c < 0x20 || c == L'"' || c == L'<' || c == L'>' || c == L'|' || c == L'*' || c == L'?') {
            return false;
        }
        if (i >= 2 && c == L':') return false; // reject ADS or extra colons
    }
    // Reject any ".." path segment
    size_t pos = 3;
    while (pos < p.size()) {
        size_t sep = p.find_first_of(L"\\/", pos);
        std::wstring_view seg = (sep == std::wstring_view::npos) ? p.substr(pos) : p.substr(pos, sep - pos);
        if (seg == L"..") return false;
        if (sep == std::wstring_view::npos) break;
        pos = sep + 1;
    }
    return true;
}

// Lazy-loaded DWM helpers (avoids eager dwmapi.dll import in tray-only mode)
inline HRESULT LazyDwmGetWindowAttribute(HWND hwnd, DWORD attr, PVOID pv, DWORD cb) {
    using Fn = HRESULT(WINAPI*)(HWND, DWORD, PVOID, DWORD);
    static Fn fn = []() -> Fn {
        HMODULE m = LoadSystemLibrary(L"dwmapi.dll");
        return m ? reinterpret_cast<Fn>(GetProcAddress(m, "DwmGetWindowAttribute")) : nullptr;
    }();
    return fn ? fn(hwnd, attr, pv, cb) : E_NOTIMPL;
}

inline HRESULT LazyDwmSetWindowAttribute(HWND hwnd, DWORD attr, LPCVOID pv, DWORD cb) {
    using Fn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    static Fn fn = []() -> Fn {
        HMODULE m = LoadSystemLibrary(L"dwmapi.dll");
        return m ? reinterpret_cast<Fn>(GetProcAddress(m, "DwmSetWindowAttribute")) : nullptr;
    }();
    return fn ? fn(hwnd, attr, pv, cb) : E_NOTIMPL;
}

// Lazy-loaded File Dialog helpers (avoids eager comdlg32.dll / comctl32.dll import in tray-only mode)
inline BOOL LazyGetOpenFileNameW(void* ofn) {
    using Fn = BOOL(WINAPI*)(void*);
    static Fn fn = []() -> Fn {
        HMODULE m = LoadSystemLibrary(L"comdlg32.dll");
        return m ? reinterpret_cast<Fn>(GetProcAddress(m, "GetOpenFileNameW")) : nullptr;
    }();
    return fn ? fn(ofn) : FALSE;
}

inline BOOL LazyGetSaveFileNameW(void* ofn) {
    using Fn = BOOL(WINAPI*)(void*);
    static Fn fn = []() -> Fn {
        HMODULE m = LoadSystemLibrary(L"comdlg32.dll");
        return m ? reinterpret_cast<Fn>(GetProcAddress(m, "GetSaveFileNameW")) : nullptr;
    }();
    return fn ? fn(ofn) : FALSE;
}

inline std::wstring GetDirectoryName(std::wstring_view path) {
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring_view::npos) return {};
    return std::wstring(path.substr(0, pos));
}

inline std::wstring GetFileName(std::wstring_view path) {
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring_view::npos) return std::wstring(path);
    return std::wstring(path.substr(pos + 1));
}

inline std::wstring GetExtension(std::wstring_view path) {
    size_t slash = path.find_last_of(L"\\/");
    size_t dot = path.rfind(L'.');
    if (dot == std::wstring_view::npos) return {};
    if (slash != std::wstring_view::npos && dot < slash) return {};
    return std::wstring(path.substr(dot));
}

inline std::wstring GetFileNameWithoutExtension(std::wstring_view path) {
    std::wstring fn = GetFileName(path);
    size_t dot = fn.rfind(L'.');
    if (dot == std::wstring::npos) return fn;
    return fn.substr(0, dot);
}

inline std::wstring CombinePath(std::wstring_view a, std::wstring_view b) {
    if (a.empty()) return std::wstring(b);
    if (b.empty()) return std::wstring(a);
    std::wstring res(a);
    if (res.back() != L'\\' && res.back() != L'/') res.push_back(L'\\');
    size_t start = 0;
    while (start < b.size() && (b[start] == L'\\' || b[start] == L'/')) ++start;
    res.append(b.substr(start));
    return res;
}

inline bool FileExists(const std::wstring& path) {
    if (path.empty()) return false;
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

inline bool DirectoryExists(const std::wstring& path) {
    if (path.empty()) return false;
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

inline std::wstring ExpandEnvStrings(const std::wstring& input) {
    if (input.find(L'%') == std::wstring::npos) return input;
    DWORD needed = ExpandEnvironmentStringsW(input.c_str(), nullptr, 0);
    if (needed == 0) return input;
    std::wstring out(needed, L'\0');
    DWORD written = ExpandEnvironmentStringsW(input.c_str(), out.data(), needed);
    if (written == 0) return input;
    if (!out.empty() && out.back() == L'\0') out.pop_back();
    return out;
}

// MSIX packaged app check (cached)
inline bool IsPackagedApp() {
    static int cached = -1;
    if (cached >= 0) return cached != 0;
    using GetCurrentPackageFullNameFn = LONG(WINAPI*)(UINT32*, PWSTR);
    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    auto fn = k32 ? reinterpret_cast<GetCurrentPackageFullNameFn>(
        GetProcAddress(k32, "GetCurrentPackageFullName")) : nullptr;
    if (!fn) {
        cached = 0;
        return false;
    }
    UINT32 len = 0;
    LONG res = fn(&len, nullptr);
    // APPMODEL_ERROR_NO_PACKAGE = 15700
    cached = (res != 15700) ? 1 : 0;
    return cached != 0;
}

// Localized compare matching StringComparer.CurrentCultureIgnoreCase
inline int CompareLocalizedIgnoreCase(std::wstring_view a, std::wstring_view b) {
    int cmp = CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE,
                              a.data(), static_cast<int>(a.size()),
                              b.data(), static_cast<int>(b.size()),
                              nullptr, nullptr, 0);
    return cmp - CSTR_EQUAL;
}

} // namespace keyvoke
