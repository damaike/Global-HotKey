#pragma once

#include "common.h"
#include <cstdint>

namespace keyvoke {

// ARGB packed color (0xAARRGGBB)
struct Color {
    uint8_t b, g, r, a;

    constexpr Color() : b(0), g(0), r(0), a(255) {}
    constexpr Color(uint8_t r_, uint8_t g_, uint8_t b_, uint8_t a_ = 255)
        : b(b_), g(g_), r(r_), a(a_) {}

    static constexpr Color FromHex(uint32_t rgb, uint8_t a_ = 255) {
        return Color(
            static_cast<uint8_t>((rgb >> 16) & 0xFF),
            static_cast<uint8_t>((rgb >> 8) & 0xFF),
            static_cast<uint8_t>(rgb & 0xFF),
            a_);
    }

    static constexpr Color FromArgb(uint32_t argb) {
        return Color(
            static_cast<uint8_t>((argb >> 16) & 0xFF),
            static_cast<uint8_t>((argb >> 8) & 0xFF),
            static_cast<uint8_t>(argb & 0xFF),
            static_cast<uint8_t>((argb >> 24) & 0xFF));
    }

    constexpr COLORREF ToColorRef() const {
        return RGB(r, g, b);
    }

    constexpr Color WithAlpha(uint8_t a_) const {
        return Color(r, g, b, a_);
    }
};

struct ThemePalette {
    Color windowBg;
    Color surface;
    Color surfaceHover;
    Color subtleSurface;
    Color border;
    Color borderStrong;

    Color textPrimary;
    Color textSecondary;
    Color textTertiary;

    Color accent;
    Color accentHover;
    Color accentSoft;
    Color accentText;

    Color success;
    Color successSoft;
    Color warning;
    Color warningSoft;
    Color danger;
    Color dangerSoft;

    Color toggleTrackOff;
    Color toggleKnob;
    Color keycapBg;
    Color keycapBorder;

    Color osdBg;
    Color osdBorder;

    Color fractionBadgeBg;
    Color fractionBadgeBorder;
    Color fractionNumerator;
    Color fractionDenominator;
    Color fractionSlash;
};

class ThemeService {
public:
    static bool DetectSystemDarkMode();
    static bool IsDark();
    static bool Refresh(); // returns true if changed
    static const ThemePalette& Palette();
    static void ApplyWindowChrome(HWND hwnd);
    static void ApplyPreferredAppMode();
    static UINT GetWindowDpi(HWND hwnd);
};

} // namespace keyvoke
