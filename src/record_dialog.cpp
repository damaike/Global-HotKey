#include "record_dialog.h"
#include "branding.h"
#include "theme.h"
#include <cmath>

namespace keyvoke {

namespace {
constexpr const wchar_t* kRecordDlgClass = L"KeyVoke_RecordHotkeyDialog";
}

uint32_t RecordHotkeyDialog::CaptureCurrentModifiers() {
    uint32_t mods = 0;
    if ((GetKeyState(VK_CONTROL) & 0x8000) || (GetAsyncKeyState(VK_CONTROL) & 0x8000))
        mods |= HotkeyBinding::kModControl;
    if ((GetKeyState(VK_MENU) & 0x8000) || (GetAsyncKeyState(VK_MENU) & 0x8000))
        mods |= HotkeyBinding::kModAlt;
    if ((GetKeyState(VK_SHIFT) & 0x8000) || (GetAsyncKeyState(VK_SHIFT) & 0x8000))
        mods |= HotkeyBinding::kModShift;
    if ((GetKeyState(VK_LWIN) & 0x8000) || (GetKeyState(VK_RWIN) & 0x8000) ||
        (GetAsyncKeyState(VK_LWIN) & 0x8000) || (GetAsyncKeyState(VK_RWIN) & 0x8000))
        mods |= HotkeyBinding::kModWin;
    return mods;
}

bool RecordHotkeyDialog::ShowModal(HWND owner,
                                   const std::wstring& actionTitle,
                                   const HotkeyBinding& initialBinding,
                                   const HotkeyBinding& defaultBinding,
                                   bool hasDefault,
                                   ConflictChecker conflictChecker,
                                   HotkeyBinding& outResult) {
    RecordHotkeyDialog dlg(owner, actionTitle, initialBinding, defaultBinding, hasDefault, std::move(conflictChecker));
    return dlg.RunModal(outResult);
}

RecordHotkeyDialog::RecordHotkeyDialog(HWND owner,
                                       const std::wstring& actionTitle,
                                       const HotkeyBinding& initialBinding,
                                       const HotkeyBinding& defaultBinding,
                                       bool hasDefault,
                                       ConflictChecker conflictChecker)
    : owner_(owner),
      actionTitle_(actionTitle),
      current_(initialBinding),
      defaultBinding_(defaultBinding),
      hasDefault_(hasDefault),
      conflictChecker_(std::move(conflictChecker)) {}

RecordHotkeyDialog::~RecordHotkeyDialog() {
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

bool RecordHotkeyDialog::RunModal(HotkeyBinding& outResult) {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = kRecordDlgClass;
    RegisterClassExW(&wc);

    dpi_ = owner_ ? ThemeService::GetWindowDpi(owner_) : ThemeService::GetWindowDpi(nullptr);
    scale_ = static_cast<float>(dpi_) / 96.0f;

    int clientW = static_cast<int>(std::lround(400.0f * scale_));
    int clientH = static_cast<int>(std::lround(235.0f * scale_));
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    RECT adj{ 0, 0, clientW, clientH };
    AdjustWindowRectEx(&adj, style, FALSE, 0);
    int winW = adj.right - adj.left;
    int winH = adj.bottom - adj.top;

    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    if (owner_) {
        RECT orc{};
        GetWindowRect(owner_, &orc);
        x = orc.left + ((orc.right - orc.left) - winW) / 2;
        y = orc.top + ((orc.bottom - orc.top) - winH) / 2;
    }

    hwnd_ = CreateWindowExW(WS_EX_DLGMODALFRAME, kRecordDlgClass,
                            AppBranding::T(L"\u4FEE\u6539\u5FEB\u6377\u952E", L"Edit Hotkey"),
                            style, x, y, winW, winH, owner_, nullptr, hInst, this);
    if (!hwnd_) return false;

    ThemeService::ApplyWindowChrome(hwnd_);
    UpdateValidation();
    ComputeLayout();

    if (owner_) EnableWindow(owner_, FALSE);
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);

    MSG msg{};
    while (!finished_ && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (owner_) {
        EnableWindow(owner_, TRUE);
        SetForegroundWindow(owner_);
    }

    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }

    if (accepted_) {
        outResult = current_;
        return true;
    }
    return false;
}

void RecordHotkeyDialog::CloseDialog(bool accepted) {
    accepted_ = accepted;
    finished_ = true;
}

void RecordHotkeyDialog::ComputeLayout() {
    if (!hwnd_) return;
    RECT cr{};
    GetClientRect(hwnd_, &cr);
    float w = static_cast<float>(cr.right - cr.left);
    float h = static_cast<float>(cr.bottom - cr.top);
    float s = scale_;

    float m = 20.0f * s;
    float btnH = 32.0f * s;
    float btnY = h - m - btnH;

    rcReset_ = hasDefault_ ? RectF{ m, btnY, 84.0f * s, btnH } : RectF{};
    rcSave_ = RectF{ w - m - 72.0f * s, btnY, 72.0f * s, btnH };
    rcCancel_ = RectF{ rcSave_.x - 8.0f * s - 72.0f * s, btnY, 72.0f * s, btnH };

    float recTop = m + 46.0f * s;
    float recBottom = btnY - (warningText_.empty() ? 16.0f * s : 36.0f * s);
    rcRecorder_ = RectF{ m, recTop, w - m * 2.0f, std::max(60.0f * s, recBottom - recTop) };
}

void RecordHotkeyDialog::UpdateValidation() {
    if (current_.IsValid()) {
        recordedText_ = current_.DisplayText();
        std::wstring conflict = conflictChecker_ ? conflictChecker_(current_) : std::wstring();
        if (!conflict.empty()) {
            warningText_ = std::wstring(AppBranding::T(L"\u4E0E\u73B0\u6709\u5FEB\u6377\u952E\u51B2\u7A81\uFF1A", L"Conflicts with: ")) + conflict;
            saveEnabled_ = false;
        } else {
            warningText_.clear();
            saveEnabled_ = true;
        }
    } else {
        recordedText_ = AppBranding::T(L"\u6309\u4E0B\u7EC4\u5408\u952E...", L"Press shortcut...");
        warningText_.clear();
        saveEnabled_ = false;
    }
    ComputeLayout();
}

RecordHotkeyDialog::HitZone RecordHotkeyDialog::HitTest(float x, float y) const {
    if (rcSave_.Contains(x, y)) return HitZone::Save;
    if (rcCancel_.Contains(x, y)) return HitZone::Cancel;
    if (hasDefault_ && rcReset_.Contains(x, y)) return HitZone::Reset;
    if (rcRecorder_.Contains(x, y)) return HitZone::Recorder;
    return HitZone::None;
}

void RecordHotkeyDialog::HandleKeyDown(WPARAM vkParam) {
    uint32_t vk = static_cast<uint32_t>(vkParam);
    if (vk == 0) return;

    uint32_t mods = CaptureCurrentModifiers();

    if (vk == VK_RETURN && mods == 0) {
        UpdateValidation();
        if (saveEnabled_) CloseDialog(true);
        return;
    }
    if (vk == VK_ESCAPE && mods == 0) {
        if (current_.IsValid()) {
            current_ = {};
            UpdateValidation();
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else {
            CloseDialog(false);
        }
        return;
    }
    if (vk == VK_BACK && mods == 0) {
        current_ = {};
        UpdateValidation();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (HotkeyBinding::IsModifierVirtualKey(vk)) {
        std::wstring prev = HotkeyBinding::FormatModifierPreview(mods);
        if (!prev.empty()) {
            recordedText_ = prev + L" + ...";
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }

    if (mods == 0) {
        warningText_ = AppBranding::T(
            L"\u8BF7\u81F3\u5C11\u6309\u4F4F\u4E00\u4E2A\u4FEE\u9970\u952E\uFF08Ctrl / Alt / Shift / Win\uFF09",
            L"Hold at least one modifier key (Ctrl / Alt / Shift / Win)");
        ComputeLayout();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    current_ = HotkeyBinding(mods, vk);
    UpdateValidation();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void RecordHotkeyDialog::Render() {
    RECT cr{};
    GetClientRect(hwnd_, &cr);
    int w = cr.right - cr.left;
    int h = cr.bottom - cr.top;
    if (!canvas_.Resize(w, h)) return;

    const auto& pal = ThemeService::Palette();
    float s = scale_;
    float m = 20.0f * s;

    canvas_.Clear(pal.windowBg);

    // Header
    RECT titleRc{ static_cast<LONG>(m), static_cast<LONG>(m), static_cast<LONG>(w - m), static_cast<LONG>(m + 22.0f * s) };
    canvas_.DrawTextClearType(actionTitle_, fonts_.Get(FontKind::UiSemiBold, 15.0f, dpi_), pal.textPrimary,
                              titleRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    RECT subRc{ static_cast<LONG>(m), static_cast<LONG>(m + 24.0f * s), static_cast<LONG>(w - m), static_cast<LONG>(m + 42.0f * s) };
    canvas_.DrawTextClearType(
        AppBranding::T(L"\u8BF7\u76F4\u63A5\u6309\u4E0B\u60F3\u8981\u8BBE\u7F6E\u7684\u7EC4\u5408\u952E\uFF08\u9700\u5305\u542B Ctrl / Alt / Shift / Win\uFF09",
                       L"Press desired key combination (Ctrl / Alt / Shift / Win + Key)"),
        fonts_.Get(FontKind::UiRegular, 11.5f, dpi_), pal.textSecondary,
        subRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Recorder card
    canvas_.FillRoundedRect(rcRecorder_.x, rcRecorder_.y, rcRecorder_.w, rcRecorder_.h, 10.0f * s, pal.surface);
    canvas_.StrokeRoundedRect(rcRecorder_.x, rcRecorder_.y, rcRecorder_.w, rcRecorder_.h, 10.0f * s,
                              recorderFocused_ ? 1.5f * s : 1.0f * s,
                              recorderFocused_ ? pal.accent : pal.borderStrong);

    float midY = rcRecorder_.y + rcRecorder_.h * 0.5f;
    RECT keyRc{ static_cast<LONG>(rcRecorder_.x + 8.0f * s), static_cast<LONG>(midY - 24.0f * s),
                static_cast<LONG>(rcRecorder_.Right() - 8.0f * s), static_cast<LONG>(midY + 4.0f * s) };
    canvas_.DrawTextClearType(recordedText_, fonts_.Get(FontKind::UiSemiBold, 17.0f, dpi_), pal.textPrimary,
                              keyRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    RECT hintRc{ static_cast<LONG>(rcRecorder_.x + 8.0f * s), static_cast<LONG>(midY + 6.0f * s),
                 static_cast<LONG>(rcRecorder_.Right() - 8.0f * s), static_cast<LONG>(midY + 24.0f * s) };
    canvas_.DrawTextClearType(
        AppBranding::T(L"Enter \u786E\u5B9A \u00B7 Esc \u6E05\u7A7A\u6216\u9000\u51FA \u00B7 Backspace \u6E05\u7A7A",
                       L"Enter Confirm \u00B7 Esc Clear/Close \u00B7 Backspace Clear"),
        fonts_.Get(FontKind::UiRegular, 11.0f, dpi_), pal.textTertiary,
        hintRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    // Warning text
    if (!warningText_.empty()) {
        RECT warnRc{ static_cast<LONG>(m), static_cast<LONG>(rcRecorder_.Bottom() + 6.0f * s),
                     static_cast<LONG>(w - m), static_cast<LONG>(rcSave_.y - 6.0f * s) };
        canvas_.DrawTextClearType(warningText_, fonts_.Get(FontKind::UiRegular, 11.5f, dpi_), pal.warning,
                                  warnRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    // Buttons
    auto drawSubtleBtn = [&](const RectF& rc, const wchar_t* label, bool hov) {
        canvas_.FillRoundedRect(rc.x, rc.y, rc.w, rc.h, 7.0f * s, hov ? pal.surfaceHover : pal.subtleSurface);
        canvas_.StrokeRoundedRect(rc.x, rc.y, rc.w, rc.h, 7.0f * s, 1.0f * s, hov ? pal.borderStrong : pal.border);
        canvas_.DrawTextClearType(label, fonts_.Get(FontKind::UiRegular, 12.5f, dpi_), pal.textPrimary,
                                  rc.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    };

    if (hasDefault_) {
        drawSubtleBtn(rcReset_, AppBranding::T(L"\u6062\u590D\u9ED8\u8BA4", L"Reset"), hovered_ == HitZone::Reset);
    }
    drawSubtleBtn(rcCancel_, AppBranding::T(L"\u53D6\u6D88", L"Cancel"), hovered_ == HitZone::Cancel);

    Color saveBg = (hovered_ == HitZone::Save && saveEnabled_) ? pal.accentHover : pal.accent;
    if (!saveEnabled_) saveBg = saveBg.WithAlpha(128);
    canvas_.FillRoundedRect(rcSave_.x, rcSave_.y, rcSave_.w, rcSave_.h, 8.0f * s, saveBg);
    canvas_.DrawTextClearType(AppBranding::T(L"\u786E\u5B9A", L"OK"),
                              fonts_.Get(FontKind::UiSemiBold, 12.5f, dpi_),
                              saveEnabled_ ? Color(255, 255, 255) : Color(255, 255, 255, 180),
                              rcSave_.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

LRESULT CALLBACK RecordHotkeyDialog::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }

    auto* self = reinterpret_cast<RecordHotkeyDialog*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            self->Render();
            self->canvas_.PresentToDC(hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            self->HandleKeyDown(wParam);
            return 0;
        case WM_MOUSEMOVE: {
            float mx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float my = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            HitZone hz = self->HitTest(mx, my);
            if (hz != self->hovered_) {
                self->hovered_ = hz;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            SetCursor(LoadCursorW(nullptr, hz != HitZone::None ? IDC_HAND : IDC_ARROW));
            return 0;
        }
        case WM_LBUTTONUP: {
            float mx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float my = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            HitZone hz = self->HitTest(mx, my);
            if (hz == HitZone::Reset && self->hasDefault_) {
                self->current_ = self->defaultBinding_;
                self->UpdateValidation();
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (hz == HitZone::Cancel) {
                self->CloseDialog(false);
            } else if (hz == HitZone::Save && self->saveEnabled_) {
                self->CloseDialog(true);
            } else if (hz == HitZone::Recorder) {
                self->recorderFocused_ = true;
                SetFocus(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_CLOSE:
            self->CloseDialog(false);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace keyvoke
