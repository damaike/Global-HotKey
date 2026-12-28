#include "canvas.h"
#include <cmath>

namespace keyvoke {

namespace {

const wchar_t* ResolveUiFontFace() {
    static const wchar_t* cached = nullptr;
    if (cached) return cached;

    // Prefer Segoe UI Variable Text on Win11, fallback to Segoe UI
    HDC hdc = GetDC(nullptr);
    bool hasVariable = false;
    if (hdc) {
        LOGFONTW lf{};
        lf.lfCharSet = DEFAULT_CHARSET;
        wcscpy_s(lf.lfFaceName, L"Segoe UI Variable Text");
        auto cb = [](const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM lp) -> int {
            *reinterpret_cast<bool*>(lp) = true;
            return 0;
        };
        EnumFontFamiliesExW(hdc, &lf, cb, reinterpret_cast<LPARAM>(&hasVariable), 0);
        ReleaseDC(nullptr, hdc);
    }
    cached = hasVariable ? L"Segoe UI Variable Text" : L"Segoe UI";
    return cached;
}

} // namespace

void FontCache::Clear() {
    for (auto& kv : cache_) {
        if (kv.second) DeleteObject(kv.second);
    }
    cache_.clear();
}

HFONT FontCache::Get(FontKind kind, float dipSize, UINT dpi) {
    // WPF FontSize is in DIPs (1/96 inch), so physical pixel height is dipSize * dpi / 96.
    int pxHeight = static_cast<int>(std::lround(dipSize * static_cast<float>(dpi) / 96.0f));
    if (pxHeight < 1) pxHeight = 1;
    uint64_t key = (static_cast<uint64_t>(kind) << 32) | static_cast<uint32_t>(pxHeight);
    auto it = cache_.find(key);
    if (it != cache_.end()) return it->second;

    LOGFONTW lf{};
    lf.lfHeight = -pxHeight;
    lf.lfQuality = CLEARTYPE_QUALITY;
    lf.lfOutPrecision = OUT_TT_PRECIS;
    lf.lfPitchAndFamily = DEFAULT_PITCH | FF_SWISS;

    switch (kind) {
        case FontKind::UiRegular:
            lf.lfWeight = FW_NORMAL;
            wcscpy_s(lf.lfFaceName, ResolveUiFontFace());
            break;
        case FontKind::UiMedium:
            lf.lfWeight = FW_MEDIUM;
            wcscpy_s(lf.lfFaceName, ResolveUiFontFace());
            break;
        case FontKind::UiSemiBold:
            lf.lfWeight = FW_SEMIBOLD;
            wcscpy_s(lf.lfFaceName, ResolveUiFontFace());
            break;
        case FontKind::Mdl2:
            lf.lfWeight = FW_NORMAL;
            lf.lfQuality = ANTIALIASED_QUALITY;
            wcscpy_s(lf.lfFaceName, L"Segoe MDL2 Assets");
            break;
    }

    HFONT hf = CreateFontIndirectW(&lf);
    cache_.emplace(key, hf);
    return hf;
}

Canvas::~Canvas() {
    Destroy();
}

void Canvas::Destroy() {
    if (memDc_) {
        if (oldBitmap_) SelectObject(memDc_, oldBitmap_);
        if (bitmap_) DeleteObject(bitmap_);
        DeleteDC(memDc_);
    }
    memDc_ = nullptr;
    bitmap_ = nullptr;
    oldBitmap_ = nullptr;
    pixels_ = nullptr;
    width_ = 0;
    height_ = 0;
}

bool Canvas::Resize(int width, int height) {
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384) return false;
    if (width == width_ && height == height_ && memDc_ && pixels_) {
        ResetClip();
        return true;
    }

    Destroy();

    HDC screenDc = GetDC(nullptr);
    memDc_ = CreateCompatibleDC(screenDc);
    ReleaseDC(nullptr, screenDc);
    if (!memDc_) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height; // top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    bitmap_ = CreateDIBSection(memDc_, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap_ || !bits) {
        Destroy();
        return false;
    }

    oldBitmap_ = static_cast<HBITMAP>(SelectObject(memDc_, bitmap_));
    pixels_ = static_cast<uint8_t*>(bits);
    width_ = width;
    height_ = height;
    SetBkMode(memDc_, TRANSPARENT);
    ResetClip();
    return true;
}

void Canvas::SetClip(int x, int y, int w, int h) {
    clip_.left = std::clamp(x, 0, width_);
    clip_.top = std::clamp(y, 0, height_);
    clip_.right = std::clamp(x + w, 0, width_);
    clip_.bottom = std::clamp(y + h, 0, height_);
    if (memDc_) {
        HRGN rgn = CreateRectRgn(clip_.left, clip_.top, clip_.right, clip_.bottom);
        SelectClipRgn(memDc_, rgn);
        DeleteObject(rgn);
    }
}

void Canvas::ResetClip() {
    clip_ = { 0, 0, width_, height_ };
    if (memDc_) SelectClipRgn(memDc_, nullptr);
}

inline void Canvas::BlendPixel(int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (a == 0) return;
    uint8_t* dst = pixels_ + (static_cast<size_t>(y) * width_ + x) * 4;
    if (a == 255) {
        dst[0] = b;
        dst[1] = g;
        dst[2] = r;
        dst[3] = 255;
        return;
    }
    uint32_t inv = 255 - a;
    uint32_t sa = a;
    // Standard Porter-Duff SrcOver on premultiplied destination
    uint32_t sb = (b * sa + 127) / 255;
    uint32_t sg = (g * sa + 127) / 255;
    uint32_t sr = (r * sa + 127) / 255;
    dst[0] = static_cast<uint8_t>(std::min<uint32_t>(255, sb + (dst[0] * inv + 127) / 255));
    dst[1] = static_cast<uint8_t>(std::min<uint32_t>(255, sg + (dst[1] * inv + 127) / 255));
    dst[2] = static_cast<uint8_t>(std::min<uint32_t>(255, sr + (dst[2] * inv + 127) / 255));
    dst[3] = static_cast<uint8_t>(std::min<uint32_t>(255, sa + (dst[3] * inv + 127) / 255));
}

void Canvas::Clear(Color c) {
    if (!pixels_) return;
    if (c.a == 0) {
        std::memset(pixels_, 0, static_cast<size_t>(width_) * height_ * 4);
        return;
    }
    uint32_t pb = (c.b * c.a + 127) / 255;
    uint32_t pg = (c.g * c.a + 127) / 255;
    uint32_t pr = (c.r * c.a + 127) / 255;
    uint32_t packed = (static_cast<uint32_t>(c.a) << 24) | (pr << 16) | (pg << 8) | pb;
    uint32_t* p32 = reinterpret_cast<uint32_t*>(pixels_);
    size_t count = static_cast<size_t>(width_) * height_;
    for (size_t i = 0; i < count; ++i) p32[i] = packed;
}

void Canvas::FillRect(float x, float y, float w, float h, Color c) {
    if (!pixels_ || w <= 0 || h <= 0 || c.a == 0) return;
    int x0 = std::max(static_cast<int>(clip_.left), static_cast<int>(std::floor(x)));
    int y0 = std::max(static_cast<int>(clip_.top), static_cast<int>(std::floor(y)));
    int x1 = std::min(static_cast<int>(clip_.right), static_cast<int>(std::ceil(x + w)));
    int y1 = std::min(static_cast<int>(clip_.bottom), static_cast<int>(std::ceil(y + h)));
    if (x0 >= x1 || y0 >= y1) return;

    if (c.a == 255) {
        uint32_t packed = (255U << 24) | (static_cast<uint32_t>(c.r) << 16) | (static_cast<uint32_t>(c.g) << 8) | c.b;
        for (int py = y0; py < y1; ++py) {
            uint32_t* row = reinterpret_cast<uint32_t*>(pixels_) + static_cast<size_t>(py) * width_;
            for (int px = x0; px < x1; ++px) row[px] = packed;
        }
    } else {
        for (int py = y0; py < y1; ++py) {
            for (int px = x0; px < x1; ++px) BlendPixel(px, py, c.r, c.g, c.b, c.a);
        }
    }
}

void Canvas::FillRoundedRect(float x, float y, float w, float h, float radius, Color c) {
    if (!pixels_ || w <= 0 || h <= 0 || c.a == 0) return;
    float r = std::min(radius, std::min(w, h) * 0.5f);
    if (r <= 0.5f) {
        FillRect(x, y, w, h, c);
        return;
    }

    int x0 = std::max(static_cast<int>(clip_.left), static_cast<int>(std::floor(x - 1.0f)));
    int y0 = std::max(static_cast<int>(clip_.top), static_cast<int>(std::floor(y - 1.0f)));
    int x1 = std::min(static_cast<int>(clip_.right), static_cast<int>(std::ceil(x + w + 1.0f)));
    int y1 = std::min(static_cast<int>(clip_.bottom), static_cast<int>(std::ceil(y + h + 1.0f)));
    if (x0 >= x1 || y0 >= y1) return;

    float cx = x + w * 0.5f;
    float cy = y + h * 0.5f;
    float bx = w * 0.5f - r;
    float by = h * 0.5f - r;

    // Fast path for interior scanlines away from rounded corners
    int innerX0 = std::max(x0, static_cast<int>(std::ceil(x + r)));
    int innerX1 = std::min(x1, static_cast<int>(std::floor(x + w - r)));
    int innerY0 = std::max(y0, static_cast<int>(std::ceil(y + r)));
    int innerY1 = std::min(y1, static_cast<int>(std::floor(y + h - r)));

    for (int py = y0; py < y1; ++py) {
        float dy = std::abs((py + 0.5f) - cy) - by;
        bool inMidY = (py >= innerY0 && py < innerY1);
        for (int px = x0; px < x1; ++px) {
            if (inMidY && px >= innerX0 && px < innerX1 && c.a == 255) {
                uint32_t packed = (255U << 24) | (static_cast<uint32_t>(c.r) << 16) | (static_cast<uint32_t>(c.g) << 8) | c.b;
                uint32_t* row = reinterpret_cast<uint32_t*>(pixels_) + static_cast<size_t>(py) * width_;
                for (; px < innerX1; ++px) row[px] = packed;
                --px;
                continue;
            }
            float dx = std::abs((px + 0.5f) - cx) - bx;
            float dist;
            if (dx > 0.0f && dy > 0.0f) {
                dist = std::sqrt(dx * dx + dy * dy) - r;
            } else {
                dist = std::max(dx, dy) - r;
            }
            float cov = std::clamp(0.5f - dist, 0.0f, 1.0f);
            if (cov > 0.0f) {
                uint8_t a = static_cast<uint8_t>(std::lround(cov * c.a));
                BlendPixel(px, py, c.r, c.g, c.b, a);
            }
        }
    }
}

void Canvas::StrokeRoundedRect(float x, float y, float w, float h, float radius, float thickness, Color c) {
    if (!pixels_ || w <= 0 || h <= 0 || thickness <= 0 || c.a == 0) return;
    float r = std::min(radius, std::min(w, h) * 0.5f);

    int x0 = std::max(static_cast<int>(clip_.left), static_cast<int>(std::floor(x - 1.0f)));
    int y0 = std::max(static_cast<int>(clip_.top), static_cast<int>(std::floor(y - 1.0f)));
    int x1 = std::min(static_cast<int>(clip_.right), static_cast<int>(std::ceil(x + w + 1.0f)));
    int y1 = std::min(static_cast<int>(clip_.bottom), static_cast<int>(std::ceil(y + h + 1.0f)));
    if (x0 >= x1 || y0 >= y1) return;

    float cx = x + w * 0.5f;
    float cy = y + h * 0.5f;
    float bx = w * 0.5f - r;
    float by = h * 0.5f - r;

    int skipX0 = static_cast<int>(std::ceil(x + thickness + 1.0f));
    int skipX1 = static_cast<int>(std::floor(x + w - thickness - 1.0f));
    int skipY0 = static_cast<int>(std::ceil(y + r + thickness + 1.0f));
    int skipY1 = static_cast<int>(std::floor(y + h - r - thickness - 1.0f));

    for (int py = y0; py < y1; ++py) {
        float dy = std::abs((py + 0.5f) - cy) - by;
        bool canSkipCenter = (py >= skipY0 && py < skipY1 && skipX0 < skipX1);
        for (int px = x0; px < x1; ++px) {
            if (canSkipCenter && px == skipX0) {
                px = skipX1 - 1;
                continue;
            }
            float dx = std::abs((px + 0.5f) - cx) - bx;
            float dist = (dx > 0.0f && dy > 0.0f)
                ? (std::sqrt(dx * dx + dy * dy) - r)
                : (std::max(dx, dy) - r);

            // Border occupies [-thickness, 0] inside the shape's outer edge
            float outerCov = std::clamp(0.5f - dist, 0.0f, 1.0f);
            float innerCov = std::clamp(0.5f - (dist + thickness), 0.0f, 1.0f);
            float cov = outerCov - innerCov;
            if (cov > 0.004f) {
                uint8_t a = static_cast<uint8_t>(std::lround(cov * c.a));
                BlendPixel(px, py, c.r, c.g, c.b, a);
            }
        }
    }
}

void Canvas::FillCircle(float cx, float cy, float radius, Color c) {
    if (!pixels_ || radius <= 0 || c.a == 0) return;
    int x0 = std::max(static_cast<int>(clip_.left), static_cast<int>(std::floor(cx - radius - 1.0f)));
    int y0 = std::max(static_cast<int>(clip_.top), static_cast<int>(std::floor(cy - radius - 1.0f)));
    int x1 = std::min(static_cast<int>(clip_.right), static_cast<int>(std::ceil(cx + radius + 1.0f)));
    int y1 = std::min(static_cast<int>(clip_.bottom), static_cast<int>(std::ceil(cy + radius + 1.0f)));

    for (int py = y0; py < y1; ++py) {
        float dy = (py + 0.5f) - cy;
        for (int px = x0; px < x1; ++px) {
            float dx = (px + 0.5f) - cx;
            float dist = std::sqrt(dx * dx + dy * dy) - radius;
            float cov = std::clamp(0.5f - dist, 0.0f, 1.0f);
            if (cov > 0.0f) {
                BlendPixel(px, py, c.r, c.g, c.b, static_cast<uint8_t>(std::lround(cov * c.a)));
            }
        }
    }
}

void Canvas::DrawLineAA(float x0, float y0, float x1, float y1, float thickness, Color c) {
    if (!pixels_ || thickness <= 0 || c.a == 0) return;
    float halfT = thickness * 0.5f;
    int minX = std::max(static_cast<int>(clip_.left), static_cast<int>(std::floor(std::min(x0, x1) - halfT - 1.5f)));
    int minY = std::max(static_cast<int>(clip_.top), static_cast<int>(std::floor(std::min(y0, y1) - halfT - 1.5f)));
    int maxX = std::min(static_cast<int>(clip_.right), static_cast<int>(std::ceil(std::max(x0, x1) + halfT + 1.5f)));
    int maxY = std::min(static_cast<int>(clip_.bottom), static_cast<int>(std::ceil(std::max(y0, y1) + halfT + 1.5f)));

    float vx = x1 - x0;
    float vy = y1 - y0;
    float lenSq = vx * vx + vy * vy;
    if (lenSq < 1e-6f) {
        FillCircle(x0, y0, halfT, c);
        return;
    }

    for (int py = minY; py < maxY; ++py) {
        for (int px = minX; px < maxX; ++px) {
            float wx = (px + 0.5f) - x0;
            float wy = (py + 0.5f) - y0;
            float t = std::clamp((wx * vx + wy * vy) / lenSq, 0.0f, 1.0f);
            float dx = wx - t * vx;
            float dy = wy - t * vy;
            float dist = std::sqrt(dx * dx + dy * dy) - halfT;
            float cov = std::clamp(0.5f - dist, 0.0f, 1.0f);
            if (cov > 0.0f) {
                BlendPixel(px, py, c.r, c.g, c.b, static_cast<uint8_t>(std::lround(cov * c.a)));
            }
        }
    }
}

void Canvas::DrawToggleSwitch(float x, float y, float scale, bool checked, bool hovered, bool enabled, const ThemePalette& p) {
    float tw = 38.0f * scale;
    float th = 21.0f * scale;
    float tr = 10.5f * scale;
    Color track = checked ? (hovered ? p.accentHover : p.accent) : p.toggleTrackOff;
    if (!enabled) track = track.WithAlpha(115);
    FillRoundedRect(x, y, tw, th, tr, track);

    float kr = 7.5f * scale;
    float margin = 3.0f * scale;
    float kcx = checked ? (x + tw - margin - kr) : (x + margin + kr);
    float kcy = y + th * 0.5f;
    Color knob = enabled ? p.toggleKnob : p.toggleKnob.WithAlpha(180);
    FillCircle(kcx, kcy, kr, knob);
}

void Canvas::BlitPremul(const IconBitmap& bmp, int dstX, int dstY, int dstW, int dstH) {
    if (!pixels_ || !bmp.IsValid() || dstW <= 0 || dstH <= 0) return;
    int x0 = std::max(static_cast<int>(clip_.left), dstX);
    int y0 = std::max(static_cast<int>(clip_.top), dstY);
    int x1 = std::min(static_cast<int>(clip_.right), dstX + dstW);
    int y1 = std::min(static_cast<int>(clip_.bottom), dstY + dstH);
    if (x0 >= x1 || y0 >= y1) return;

    bool exactSize = (bmp.width == dstW && bmp.height == dstH);
    for (int py = y0; py < y1; ++py) {
        int sy = exactSize ? (py - dstY) : ((py - dstY) * bmp.height / dstH);
        for (int px = x0; px < x1; ++px) {
            int sx = exactSize ? (px - dstX) : ((px - dstX) * bmp.width / dstW);
            const uint8_t* src = bmp.bgra.data() + (static_cast<size_t>(sy) * bmp.width + sx) * 4;
            uint8_t sa = src[3];
            if (sa == 0) continue;
            uint8_t* dst = pixels_ + (static_cast<size_t>(py) * width_ + px) * 4;
            if (sa == 255) {
                dst[0] = src[0];
                dst[1] = src[1];
                dst[2] = src[2];
                dst[3] = 255;
            } else {
                uint32_t inv = 255 - sa;
                dst[0] = static_cast<uint8_t>(std::min<uint32_t>(255, src[0] + (dst[0] * inv + 127) / 255));
                dst[1] = static_cast<uint8_t>(std::min<uint32_t>(255, src[1] + (dst[1] * inv + 127) / 255));
                dst[2] = static_cast<uint8_t>(std::min<uint32_t>(255, src[2] + (dst[2] * inv + 127) / 255));
                dst[3] = static_cast<uint8_t>(std::min<uint32_t>(255, sa + (dst[3] * inv + 127) / 255));
            }
        }
    }
}

void Canvas::DrawTextClearType(std::wstring_view text, HFONT font, Color color, const RECT& rc, UINT dtFlags) {
    if (!memDc_ || text.empty()) return;
    HGDIOBJ oldFont = SelectObject(memDc_, font);
    SetTextColor(memDc_, color.ToColorRef());
    RECT r = rc;
    DrawTextW(memDc_, text.data(), static_cast<int>(text.size()), &r, dtFlags | DT_NOPREFIX);
    SelectObject(memDc_, oldFont);
}

void Canvas::DrawTextLayered(std::wstring_view text, HFONT font, Color color, const RECT& rc, UINT dtFlags) {
    if (!pixels_ || text.empty()) return;
    int rw = rc.right - rc.left;
    int rh = rc.bottom - rc.top;
    if (rw <= 0 || rh <= 0) return;

    // Render white-on-black text into temporary DIB to obtain crisp alpha mask for UpdateLayeredWindow
    Canvas mask;
    if (!mask.Resize(rw, rh)) return;
    mask.Clear(Color(0, 0, 0, 255));

    HGDIOBJ oldFont = SelectObject(mask.Hdc(), font);
    SetTextColor(mask.Hdc(), RGB(255, 255, 255));
    RECT localRc{ 0, 0, rw, rh };
    DrawTextW(mask.Hdc(), text.data(), static_cast<int>(text.size()), &localRc, dtFlags | DT_NOPREFIX);
    SelectObject(mask.Hdc(), oldFont);
    GdiFlush();

    const uint8_t* mp = mask.Pixels();
    for (int y = 0; y < rh; ++y) {
        int dy = rc.top + y;
        if (dy < clip_.top || dy >= clip_.bottom) continue;
        for (int x = 0; x < rw; ++x) {
            int dx = rc.left + x;
            if (dx < clip_.left || dx >= clip_.right) continue;
            const uint8_t* m = mp + (static_cast<size_t>(y) * rw + x) * 4;
            // Average RGB coverage from ClearType/AA mask
            uint32_t cov = (static_cast<uint32_t>(m[0]) + m[1] + m[2]) / 3;
            if (cov > 0) {
                uint8_t a = static_cast<uint8_t>((cov * color.a + 127) / 255);
                BlendPixel(dx, dy, color.r, color.g, color.b, a);
            }
        }
    }
}

SIZE Canvas::MeasureText(std::wstring_view text, HFONT font) {
    SIZE sz{ 0, 0 };
    if (!memDc_ || text.empty()) return sz;
    HGDIOBJ oldFont = SelectObject(memDc_, font);
    GetTextExtentPoint32W(memDc_, text.data(), static_cast<int>(text.size()), &sz);
    SelectObject(memDc_, oldFont);
    return sz;
}

void Canvas::PresentToDC(HDC targetDc, int x, int y) const {
    if (!memDc_ || !targetDc || width_ <= 0 || height_ <= 0) return;
    BitBlt(targetDc, x, y, width_, height_, memDc_, 0, 0, SRCCOPY);
}

} // namespace keyvoke
