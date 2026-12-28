#pragma once

#include "theme.h"
#include "app_discovery.h"
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

namespace keyvoke {

struct RectF {
    float x = 0, y = 0, w = 0, h = 0;

    float Right() const { return x + w; }
    float Bottom() const { return y + h; }
    bool Contains(float px, float py) const {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
    RECT ToRect() const {
        return RECT{ static_cast<LONG>(x), static_cast<LONG>(y),
                     static_cast<LONG>(x + w), static_cast<LONG>(y + h) };
    }
};

enum class FontKind : uint8_t {
    UiRegular = 0,
    UiMedium = 1,
    UiSemiBold = 2,
    Mdl2 = 3
};

// Lightweight DPI-aware font cache
class FontCache {
public:
    ~FontCache() { Clear(); }
    void Clear();
    HFONT Get(FontKind kind, float dipSize, UINT dpi);

private:
    std::unordered_map<uint64_t, HFONT> cache_;
};

// Ultra-fast 32-bit BGRA software anti-aliased canvas + native ClearType GDI text
class Canvas {
public:
    Canvas() = default;
    ~Canvas();

    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    bool Resize(int width, int height);
    void Release() { Destroy(); }
    int Width() const { return width_; }
    int Height() const { return height_; }
    HDC Hdc() const { return memDc_; }
    uint8_t* Pixels() const { return pixels_; }

    // Clip rect in physical pixels
    void SetClip(int x, int y, int w, int h);
    void ResetClip();

    void Clear(Color color); // opaque or transparent (for layered OSD)
    void FillRect(float x, float y, float w, float h, Color color);
    void FillRoundedRect(float x, float y, float w, float h, float radius, Color color);
    void StrokeRoundedRect(float x, float y, float w, float h, float radius, float thickness, Color color);
    void FillCircle(float cx, float cy, float radius, Color color);
    void DrawLineAA(float x0, float y0, float x1, float y1, float thickness, Color color);
    void DrawToggleSwitch(float x, float y, float scale, bool checked, bool hovered, bool enabled, const ThemePalette& p);

    // High-quality premultiplied BGRA bitmap blitting (alpha-blended)
    void BlitPremul(const IconBitmap& bmp, int dstX, int dstY, int dstW, int dstH);

    // Native ClearType GDI text onto opaque canvas surfaces
    void DrawTextClearType(std::wstring_view text, HFONT font, Color color,
                           const RECT& rc, UINT dtFlags);

    // Alpha-preserving text for layered translucent windows (Volume OSD)
    void DrawTextLayered(std::wstring_view text, HFONT font, Color color,
                         const RECT& rc, UINT dtFlags);

    SIZE MeasureText(std::wstring_view text, HFONT font);

    void PresentToDC(HDC targetDc, int x = 0, int y = 0) const;

private:
    void Destroy();
    inline void BlendPixel(int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a);

    HDC memDc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HBITMAP oldBitmap_ = nullptr;
    uint8_t* pixels_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    RECT clip_{ 0, 0, 0, 0 };
};

} // namespace keyvoke
