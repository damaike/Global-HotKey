#include "theme.h"

namespace keyvoke {

namespace {

constexpr ThemePalette kLightPalette = {
    Color::FromHex(0xF3F5F9), // windowBg
    Color::FromHex(0xFFFFFF), // surface
    Color::FromHex(0xF8FAFC), // surfaceHover
    Color::FromHex(0xEEF2F7), // subtleSurface
    Color::FromHex(0xE2E8F0), // border
    Color::FromHex(0xCBD5E1), // borderStrong

    Color::FromHex(0x0F172A), // textPrimary
    Color::FromHex(0x64748B), // textSecondary
    Color::FromHex(0x94A3B8), // textTertiary

    Color::FromHex(0x2563EB), // accent
    Color::FromHex(0x1D4ED8), // accentHover
    Color::FromHex(0xDBEAFE), // accentSoft
    Color::FromHex(0x1D4ED8), // accentText

    Color::FromHex(0x16A34A), // success
    Color::FromHex(0xDCFCE7), // successSoft
    Color::FromHex(0xD97706), // warning
    Color::FromHex(0xFEF3C7), // warningSoft
    Color::FromHex(0xDC2626), // danger
    Color::FromHex(0xFEE2E2), // dangerSoft

    Color::FromHex(0xCBD5E1), // toggleTrackOff
    Color::FromHex(0xFFFFFF), // toggleKnob
    Color::FromHex(0xF1F5F9), // keycapBg
    Color::FromHex(0xCBD5E1), // keycapBorder

    Color::FromArgb(0xEBFFFFFF), // osdBg
    Color::FromHex(0xD4DBE6),    // osdBorder

    Color::FromHex(0xEEF4FF), // fractionBadgeBg
    Color::FromHex(0xD4E3FC), // fractionBadgeBorder
    Color::FromHex(0x1D4ED8), // fractionNumerator
    Color::FromHex(0x64748B), // fractionDenominator
    Color::FromHex(0xA3BCE6), // fractionSlash
};

constexpr ThemePalette kDarkPalette = {
    Color::FromHex(0x181A1F), // windowBg
    Color::FromHex(0x22252C), // surface
    Color::FromHex(0x2A2E37), // surfaceHover
    Color::FromHex(0x2C303A), // subtleSurface
    Color::FromHex(0x323743), // border
    Color::FromHex(0x454C5C), // borderStrong

    Color::FromHex(0xF1F5F9), // textPrimary
    Color::FromHex(0x94A3B8), // textSecondary
    Color::FromHex(0x64748B), // textTertiary

    Color::FromHex(0x3B82F6), // accent
    Color::FromHex(0x60A5FA), // accentHover
    Color::FromHex(0x1E3A5F), // accentSoft
    Color::FromHex(0x93C5FD), // accentText

    Color::FromHex(0x4ADE80), // success
    Color::FromHex(0x143624), // successSoft
    Color::FromHex(0xFBBF24), // warning
    Color::FromHex(0x3B2E14), // warningSoft
    Color::FromHex(0xF87171), // danger
    Color::FromHex(0x3F1D24), // dangerSoft

    Color::FromHex(0x475569), // toggleTrackOff
    Color::FromHex(0xFFFFFF), // toggleKnob
    Color::FromHex(0x2D323D), // keycapBg
    Color::FromHex(0x444B5A), // keycapBorder

    Color::FromArgb(0xEB22252C), // osdBg
    Color::FromHex(0x3D4352),    // osdBorder

    Color::FromHex(0x1D2B42), // fractionBadgeBg
    Color::FromHex(0x2C3F60), // fractionBadgeBorder
    Color::FromHex(0x93C5FD), // fractionNumerator
    Color::FromHex(0x7C96B8), // fractionDenominator
    Color::FromHex(0x47638E), // fractionSlash
};

bool g_initialized = false;
bool g_isDark = false;

} // namespace

bool ThemeService::DetectSystemDarkMode() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD val = 1;
    DWORD size = sizeof(val);
    DWORD type = 0;
    LSTATUS st = RegQueryValueExW(hKey, L"AppsUseLightTheme", nullptr, &type,
                                  reinterpret_cast<BYTE*>(&val), &size);
    RegCloseKey(hKey);
    return (st == ERROR_SUCCESS && type == REG_DWORD && val == 0);
}

bool ThemeService::IsDark() {
    if (!g_initialized) {
        g_isDark = DetectSystemDarkMode();
        g_initialized = true;
    }
    return g_isDark;
}

bool ThemeService::Refresh() {
    bool dark = DetectSystemDarkMode();
    bool changed = (!g_initialized || g_isDark != dark);
    g_isDark = dark;
    g_initialized = true;
    if (changed) ApplyPreferredAppMode();
    return changed;
}

const ThemePalette& ThemeService::Palette() {
    return IsDark() ? kDarkPalette : kLightPalette;
}

void ThemeService::ApplyPreferredAppMode() {
    // Enable dark/auto Win32 context menus on Windows 10 1903+ / Windows 11 (uxtheme ordinal 135 & 136)
    HMODULE ux = GetModuleHandleW(L"uxtheme.dll");
    if (!ux) ux = LoadSystemLibrary(L"uxtheme.dll");
    if (!ux) return;
    using SetPreferredAppModeFn = int(WINAPI*)(int);
    using FlushMenuThemesFn = void(WINAPI*)();
    auto setMode = reinterpret_cast<SetPreferredAppModeFn>(GetProcAddress(ux, MAKEINTRESOURCEA(135)));
    auto flushMenus = reinterpret_cast<FlushMenuThemesFn>(GetProcAddress(ux, MAKEINTRESOURCEA(136)));
    if (setMode) setMode(IsDark() ? 2 : 3); // ForceDark / ForceLight
    if (flushMenus) flushMenus();
}

void ThemeService::ApplyWindowChrome(HWND hwnd) {
    if (!hwnd) return;
    BOOL useDark = IsDark() ? TRUE : FALSE;
    // DWMWA_USE_IMMERSIVE_DARK_MODE (20), fallback 19 for older Win10
    if (FAILED(LazyDwmSetWindowAttribute(hwnd, 20, &useDark, sizeof(useDark)))) {
        LazyDwmSetWindowAttribute(hwnd, 19, &useDark, sizeof(useDark));
    }
    int cornerPref = 2; // DWMWCP_ROUND
    LazyDwmSetWindowAttribute(hwnd, 33, &cornerPref, sizeof(cornerPref));
}

UINT ThemeService::GetWindowDpi(HWND hwnd) {
    using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
    static auto fn = reinterpret_cast<GetDpiForWindowFn>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    if (fn && hwnd) {
        UINT d = fn(hwnd);
        if (d > 0) return d;
    }
    HDC hdc = GetDC(hwnd);
    UINT dpi = hdc ? static_cast<UINT>(GetDeviceCaps(hdc, LOGPIXELSX)) : 96;
    if (hdc) ReleaseDC(hwnd, hdc);
    return dpi ? dpi : 96;
}

} // namespace keyvoke
