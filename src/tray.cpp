#include "tray.h"
#include "branding.h"
#include "theme.h"
#include <shellapi.h>
#include <cmath>

namespace keyvoke {

namespace {

constexpr const wchar_t* kTrayClassName = L"KeyVoke_TrayHost";

bool PointInPolygon(float px, float py, const float* vx, const float* vy, int n) {
    bool inside = false;
    for (int i = 0, j = n - 1; i < n; j = i++) {
        if (((vy[i] > py) != (vy[j] > py)) &&
            (px < (vx[j] - vx[i]) * (py - vy[i]) / (vy[j] - vy[i]) + vx[i])) {
            inside = !inside;
        }
    }
    return inside;
}

} // namespace

// Zero-GDI+ software-rendered 32x32 4x4 supersampled anti-aliased rounded icon + lightning bolt!
HICON TrayService::CreateAppIcon(bool paused) {
    constexpr int W = 32;
    constexpr int H = 32;

    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = W;
    bi.bV5Height = -H;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC hdc = GetDC(nullptr);
    HBITMAP hColor = CreateDIBSection(hdc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, hdc);
    if (!hColor || !bits) return nullptr;

    uint8_t* px = static_cast<uint8_t*>(bits);

    const float topR = paused ? 120.0f : 59.0f;
    const float topG = paused ? 130.0f : 130.0f;
    const float topB = paused ? 145.0f : 246.0f;
    const float botR = paused ? 90.0f : 37.0f;
    const float botG = paused ? 98.0f : 99.0f;
    const float botB = paused ? 110.0f : 235.0f;

    static constexpr float kBoltX[6] = { 18.2f, 10.0f, 15.6f, 13.8f, 22.0f, 16.4f };
    static constexpr float kBoltY[6] = {  6.5f, 17.5f, 17.5f, 25.5f, 14.5f, 14.5f };

    // 4x4 supersampling for crisp edges
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float accR = 0, accG = 0, accB = 0, accA = 0;
            for (int sy = 0; sy < 4; ++sy) {
                float fy = y + (sy + 0.5f) * 0.25f;
                for (int sx = 0; sx < 4; ++sx) {
                    float fx = x + (sx + 0.5f) * 0.25f;

                    // Rounded rect [2, 30] x [2, 30], radius 7
                    float dx = std::abs(fx - 16.0f) - 7.0f;
                    float dy = std::abs(fy - 16.0f) - 7.0f;
                    float dist = (dx > 0 && dy > 0) ? (std::sqrt(dx * dx + dy * dy) - 7.0f)
                                                    : (std::max(dx, dy) - 7.0f);
                    if (dist <= 0.0f) {
                        accA += 1.0f;
                        if (PointInPolygon(fx, fy, kBoltX, kBoltY, 6)) {
                            accR += 255.0f;
                            accG += 255.0f;
                            accB += 255.0f;
                        } else {
                            float t = std::clamp((fx + fy) / 64.0f, 0.0f, 1.0f);
                            accR += topR + (botR - topR) * t;
                            accG += topG + (botG - topG) * t;
                            accB += topB + (botB - topB) * t;
                        }
                    }
                }
            }
            size_t i = (static_cast<size_t>(y) * W + x) * 4;
            if (accA > 0.0f) {
                uint8_t a = static_cast<uint8_t>(std::lround(accA / 16.0f * 255.0f));
                px[i + 0] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(accB / accA)), 0, 255));
                px[i + 1] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(accG / accA)), 0, 255));
                px[i + 2] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(accR / accA)), 0, 255));
                px[i + 3] = a;
            } else {
                px[i + 0] = px[i + 1] = px[i + 2] = px[i + 3] = 0;
            }
        }
    }

    HBITMAP hMask = CreateBitmap(W, H, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmColor = hColor;
    ii.hbmMask = hMask;
    HICON hIcon = CreateIconIndirect(&ii);
    DeleteObject(hColor);
    DeleteObject(hMask);
    return hIcon;
}

TrayService::TrayService(Callbacks callbacks) : callbacks_(std::move(callbacks)) {
    activeIcon_ = CreateAppIcon(false);
    pausedIcon_ = CreateAppIcon(true);
    taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = kTrayClassName;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(0, kTrayClassName, L"KeyVoke_TrayHost", 0,
                            0, 0, 0, 0, nullptr, nullptr, hInst, this);
    AddTrayIcon();
}

TrayService::~TrayService() {
    if (iconAdded_ && hwnd_) {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = hwnd_;
        nid.uID = kTrayIconId;
        Shell_NotifyIconW(NIM_DELETE, &nid);
        iconAdded_ = false;
    }
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (activeIcon_) { DestroyIcon(activeIcon_); activeIcon_ = nullptr; }
    if (pausedIcon_) { DestroyIcon(pausedIcon_); pausedIcon_ = nullptr; }
}

void TrayService::AddTrayIcon() {
    if (!hwnd_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_TRAY_ICON;
    nid.hIcon = isPaused_ ? pausedIcon_ : activeIcon_;
    std::wstring tip = AppBranding::DisplayName();
    if (isPaused_) tip += AppBranding::T(L" (\u5DF2\u6682\u505C)", L" (Paused)");
    wcsncpy_s(nid.szTip, tip.c_str(), _TRUNCATE);
    iconAdded_ = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
}

void TrayService::UpdateState(bool isPaused, bool isAutoStart) {
    isPaused_ = isPaused;
    isAutoStart_ = isAutoStart;
    if (!hwnd_ || !iconAdded_) return;

    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_ICON | NIF_TIP;
    nid.hIcon = isPaused_ ? pausedIcon_ : activeIcon_;
    std::wstring tip = AppBranding::DisplayName();
    if (isPaused_) tip += AppBranding::T(L" (\u5DF2\u6682\u505C)", L" (Paused)");
    wcsncpy_s(nid.szTip, tip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void TrayService::ShowContextMenu() {
    ThemeService::Refresh();
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    AppendMenuW(menu, MF_STRING, kCmdOpen, AppBranding::T(L"\u6253\u5F00\u8BBE\u7F6E", L"Open Settings"));
    SetMenuDefaultItem(menu, kCmdOpen, FALSE);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (isPaused_ ? MF_CHECKED : MF_UNCHECKED), kCmdPause,
                AppBranding::T(L"\u6682\u505C\u5168\u5C40\u5FEB\u6377\u952E", L"Pause Global Hotkeys"));
    AppendMenuW(menu, MF_STRING | (isAutoStart_ ? MF_CHECKED : MF_UNCHECKED), kCmdAutoStart,
                AppBranding::T(L"\u5F00\u673A\u81EA\u542F\u52A8", L"Start with Windows"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdExit, AppBranding::T(L"\u9000\u51FA", L"Exit"));

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);
    UINT cmd = TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
                              pt.x, pt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);

    if (cmd == kCmdOpen && callbacks_.onOpen) callbacks_.onOpen();
    else if (cmd == kCmdPause && callbacks_.onTogglePause) callbacks_.onTogglePause();
    else if (cmd == kCmdAutoStart && callbacks_.onToggleAutoStart) callbacks_.onToggleAutoStart();
    else if (cmd == kCmdExit && callbacks_.onExit) callbacks_.onExit();
}

LRESULT CALLBACK TrayService::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }

    auto* self = reinterpret_cast<TrayService*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self) {
        if (msg == WM_TRAY_ICON) {
            UINT ev = LOWORD(lParam);
            if (ev == WM_LBUTTONUP) {
                if (self->callbacks_.onToggleWindow) self->callbacks_.onToggleWindow();
                return 0;
            } else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
                self->ShowContextMenu();
                return 0;
            }
        } else if (msg == WM_SETTINGCHANGE) {
            if (lParam && EqualsIgnoreCase(reinterpret_cast<const wchar_t*>(lParam), L"ImmersiveColorSet")) {
                if (ThemeService::Refresh() && self->callbacks_.onThemeChanged) {
                    self->callbacks_.onThemeChanged();
                }
            }
        } else if (self->taskbarCreatedMsg_ && msg == self->taskbarCreatedMsg_) {
            self->AddTrayIcon();
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace keyvoke
