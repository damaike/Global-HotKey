#include "volume_osd.h"
#include "branding.h"
#include "theme.h"
#include <cmath>

namespace keyvoke {

namespace {
constexpr const wchar_t* kOsdClassName = L"KeyVoke_VolumeOsd";
constexpr float kOsdDipW = 236.0f;
constexpr float kOsdDipH = 56.0f;
}

VolumeOsdWindow::VolumeOsdWindow() = default;

VolumeOsdWindow::~VolumeOsdWindow() {
    if (hwnd_) {
        KillTimer(hwnd_, kHideTimerId);
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

void VolumeOsdWindow::EnsureCreated() {
    if (hwnd_) return;
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = kOsdClassName;
    RegisterClassExW(&wc);

    DWORD exStyle = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE;
    hwnd_ = CreateWindowExW(exStyle, kOsdClassName, L"", WS_POPUP,
                            0, 0, 236, 56, nullptr, nullptr, hInst, this);
    dpi_ = ThemeService::GetWindowDpi(hwnd_);
}

void VolumeOsdWindow::ShowVolume(int percent, bool isMuted) {
    EnsureCreated();
    if (!hwnd_) return;

    percent_ = std::clamp(percent, 0, 100);
    isMuted_ = isMuted;

    PositionOnActiveMonitor();
    RenderAndPresent();

    if (!visible_) {
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        visible_ = true;
    }
    SetTimer(hwnd_, kHideTimerId, 1100, nullptr);
}

void VolumeOsdWindow::Hide() {
    if (hwnd_) {
        KillTimer(hwnd_, kHideTimerId);
        ShowWindow(hwnd_, SW_HIDE);
    }
    canvas_.Release();
    visible_ = false;
}

void VolumeOsdWindow::OnThemeChanged() {
    if (visible_ && hwnd_) {
        RenderAndPresent();
    }
}

void VolumeOsdWindow::PositionOnActiveMonitor() {
    HMONITOR hMon = nullptr;
    HWND fgWnd = GetForegroundWindow();
    if (fgWnd && fgWnd != hwnd_ && IsWindow(fgWnd)) {
        hMon = MonitorFromWindow(fgWnd, MONITOR_DEFAULTTONEAREST);
    }
    if (!hMon) {
        POINT pt{};
        if (GetCursorPos(&pt)) {
            hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        }
    }
    if (!hMon) return;

    // Query monitor DPI for crisp rendering
    using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    HMODULE shcore = GetModuleHandleW(L"shcore.dll");
    if (!shcore) shcore = LoadSystemLibrary(L"shcore.dll");
    if (shcore) {
        auto getDpi = reinterpret_cast<GetDpiForMonitorFn>(GetProcAddress(shcore, "GetDpiForMonitor"));
        UINT dx = 96, dy = 96;
        if (getDpi && SUCCEEDED(getDpi(hMon, 0, &dx, &dy)) && dx > 0) {
            dpi_ = dx;
        }
    }

    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) return;

    float scale = static_cast<float>(dpi_) / 96.0f;
    int pxW = static_cast<int>(std::lround(kOsdDipW * scale));
    int pxH = static_cast<int>(std::lround(kOsdDipH * scale));
    int bottomMargin = static_cast<int>(std::lround(28.0f * scale));

    int workW = mi.rcWork.right - mi.rcWork.left;
    int x = mi.rcWork.left + (workW - pxW) / 2;
    int y = mi.rcWork.bottom - pxH - bottomMargin;

    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, pxW, pxH, SWP_NOACTIVATE);
}

void VolumeOsdWindow::RenderAndPresent() {
    if (!hwnd_) return;
    float scale = static_cast<float>(dpi_) / 96.0f;
    int pxW = static_cast<int>(std::lround(kOsdDipW * scale));
    int pxH = static_cast<int>(std::lround(kOsdDipH * scale));
    if (!canvas_.Resize(pxW, pxH)) return;

    const auto& pal = ThemeService::Palette();
    canvas_.Clear(Color(0, 0, 0, 0));

    float margin = 6.0f * scale;
    float cardX = margin;
    float cardY = margin;
    float cardW = pxW - margin * 2.0f;
    float cardH = pxH - margin * 2.0f;
    float radius = 12.0f * scale;

    canvas_.FillRoundedRect(cardX, cardY, cardW, cardH, radius, pal.osdBg);
    canvas_.StrokeRoundedRect(cardX, cardY, cardW, cardH, radius, std::max(1.0f, scale), pal.osdBorder);

    float padX = 14.0f * scale;
    float contentLeft = cardX + padX;
    float contentRight = cardX + cardW - padX;
    float centerY = cardY + cardH * 0.5f;

    // Speaker glyph (Segoe MDL2 Assets)
    const wchar_t* glyph = (isMuted_ || percent_ == 0) ? L"\uE74F" : (percent_ < 50 ? L"\uE993" : L"\uE767");
    float iconW = 20.0f * scale;
    RECT iconRc{
        static_cast<LONG>(contentLeft),
        static_cast<LONG>(cardY),
        static_cast<LONG>(contentLeft + iconW),
        static_cast<LONG>(cardY + cardH)
    };
    canvas_.DrawTextLayered(glyph, fonts_.Get(FontKind::Mdl2, 16.0f, dpi_), pal.accent,
                            iconRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Percent / Muted text
    float pctW = 38.0f * scale;
    std::wstring pctText = isMuted_
        ? std::wstring(AppBranding::T(L"\u9759\u97F3", L"Mute"))
        : (IntToWStr(percent_) + L"%");
    RECT pctRc{
        static_cast<LONG>(contentRight - pctW),
        static_cast<LONG>(cardY),
        static_cast<LONG>(contentRight),
        static_cast<LONG>(cardY + cardH)
    };
    canvas_.DrawTextLayered(pctText, fonts_.Get(FontKind::UiSemiBold, 12.5f, dpi_), pal.textPrimary,
                            pctRc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    // Progress bar track + fill
    float barLeft = contentLeft + iconW + 6.0f * scale;
    float barRight = contentRight - pctW - 8.0f * scale;
    float barW = std::max(10.0f, barRight - barLeft);
    float barH = 6.0f * scale;
    float barY = centerY - barH * 0.5f;
    float barR = barH * 0.5f;

    canvas_.FillRoundedRect(barLeft, barY, barW, barH, barR, pal.subtleSurface);
    if (!isMuted_ && percent_ > 0) {
        float fillW = barW * static_cast<float>(percent_) / 100.0f;
        if (fillW > 0.5f) {
            canvas_.FillRoundedRect(barLeft, barY, std::max(barH, fillW), barH, barR, pal.accent);
        }
    }

    RECT wr{};
    GetWindowRect(hwnd_, &wr);
    POINT ptDst{ wr.left, wr.top };
    POINT ptSrc{ 0, 0 };
    SIZE szWnd{ pxW, pxH };
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;

    UpdateLayeredWindow(hwnd_, nullptr, &ptDst, &szWnd, canvas_.Hdc(), &ptSrc, 0, &bf, ULW_ALPHA);
}

LRESULT CALLBACK VolumeOsdWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    auto* self = reinterpret_cast<VolumeOsdWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self && msg == WM_TIMER && wParam == kHideTimerId) {
        self->Hide();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace keyvoke
