#include "main_window.h"
#include "app.h"
#include "edit_dialog.h"
#include "record_dialog.h"
#include "autostart.h"
#include "config.h"
#include "branding.h"
#include "theme.h"
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <cmath>

namespace keyvoke {

namespace {
constexpr const wchar_t* kMainWndClass = L"KeyVoke_MainWindow";
} // namespace

MainWindow::MainWindow(AppController& app) : app_(app) {}

MainWindow::~MainWindow() {
    if (importBridge_) {
        AcquireSRWLockExclusive(&importBridge_->lock);
        importBridge_->closed = true;
        importBridge_->hwnd = nullptr;
        importBridge_->apps.clear();
        ReleaseSRWLockExclusive(&importBridge_->lock);
        importBridge_->Release();
        importBridge_ = nullptr;
    }
    if (iconLoader_) iconLoader_->Close();
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

bool MainWindow::EnsureCreated(bool transparentProbe) {
    if (hwnd_) return true;

    ThemeService::Refresh();

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    wc.hIconSm = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = kMainWndClass;
    RegisterClassExW(&wc);

    dpi_ = ThemeService::GetWindowDpi(nullptr);
    scale_ = static_cast<float>(dpi_) / 96.0f;

    int clientW = static_cast<int>(std::lround(780.0f * scale_));
    int clientH = static_cast<int>(std::lround(640.0f * scale_));
    DWORD style = WS_OVERLAPPEDWINDOW;
    DWORD exStyle = transparentProbe ? (WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE) : 0;
    RECT adj{ 0, 0, clientW, clientH };
    AdjustWindowRectEx(&adj, style, FALSE, exStyle);
    int winW = adj.right - adj.left;
    int winH = adj.bottom - adj.top;

    // Center on primary monitor work area
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int x = work.left + ((work.right - work.left) - winW) / 2;
    int y = work.top + ((work.bottom - work.top) - winH) / 2;

    hwnd_ = CreateWindowExW(exStyle, kMainWndClass, AppBranding::DisplayName(), style,
                            x, y, winW, winH, nullptr, nullptr, hInst, this);
    if (!hwnd_) return false;

    if (transparentProbe) {
        SetLayeredWindowAttributes(hwnd_, 0, 0, LWA_ALPHA);
    }

    dpi_ = ThemeService::GetWindowDpi(hwnd_);
    scale_ = static_cast<float>(dpi_) / 96.0f;
    ThemeService::ApplyWindowChrome(hwnd_);
    iconLoader_ = std::make_unique<IconLoader>(hwnd_);
    importBridge_ = new ImportBridge();
    importBridge_->hwnd = hwnd_;
    ComputeStaticChrome();
    return true;
}

void MainWindow::ShowAndActivate() {
    if (!EnsureCreated(false)) return;
    RefreshView();
    if (!IsWindowVisible(hwnd_)) {
        ShowWindow(hwnd_, SW_SHOW);
    }
    if (IsIconic(hwnd_)) {
        ShowWindow(hwnd_, SW_RESTORE);
    }
    SetForegroundWindow(hwnd_);
    BringWindowToTop(hwnd_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::HideWindow() {
    if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
    canvas_.Release();
}

void MainWindow::CloseForExit() {
    if (importBridge_) {
        AcquireSRWLockExclusive(&importBridge_->lock);
        importBridge_->closed = true;
        importBridge_->hwnd = nullptr;
        importBridge_->apps.clear();
        ReleaseSRWLockExclusive(&importBridge_->lock);
        importBridge_->Release();
        importBridge_ = nullptr;
    }
    if (iconLoader_) iconLoader_->Close();
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

bool MainWindow::IsVisible() const {
    return hwnd_ && IsWindowVisible(hwnd_);
}

bool MainWindow::IsMinimized() const {
    return hwnd_ && IsIconic(hwnd_);
}

void MainWindow::InvalidateRows() {
    rowsDirty_ = true;
}

void MainWindow::OnThemeChanged() {
    if (hwnd_) {
        ThemeService::ApplyWindowChrome(hwnd_);
        if (iconLoader_) iconLoader_->Reset();
        InvalidateRows();
        if (IsVisible()) {
            RefreshView();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }
}

void MainWindow::RefreshView() {
    const auto& cfg = app_.Config();
    bool paused = app_.Hotkeys().IsPaused();
    bool autoStart = app_.IsAutoStartEnabled();

    bool stateChanged = (cachedPaused_ != paused ||
                         cachedAutoStart_ != autoStart ||
                         cachedStartMin_ != cfg.startMinimizedToTray ||
                         cachedVolumeOsd_ != cfg.showVolumeOsd);
    cachedPaused_ = paused;
    cachedAutoStart_ = autoStart;
    cachedStartMin_ = cfg.startMinimizedToTray;
    cachedVolumeOsd_ = cfg.showVolumeOsd;

    const auto& regErrs = app_.Hotkeys().RegistrationErrors();
    bool hasErrors = !regErrs.empty();
    if (!rowsDirty_ && !hadRegistrationErrors_ && !hasErrors) {
        if (stateChanged && hwnd_ && IsVisible()) {
            ComputeStaticChrome();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }

    // Build sorted custom indices
    std::vector<size_t> order;
    order.reserve(cfg.customHotkeys.size());
    for (size_t i = 0; i < cfg.customHotkeys.size(); ++i) order.push_back(i);

    const std::wstring& sortBy = cfg.customSortBy;
    bool desc = cfg.customSortDescending;
    if (sortBy == CustomSortModes::Name) {
        std::sort(order.begin(), order.end(), [&](size_t ia, size_t ib) {
            const auto& a = cfg.customHotkeys[ia];
            const auto& b = cfg.customHotkeys[ib];
            int cmp = CompareLocalizedIgnoreCase(a.name, b.name);
            if (cmp == 0) cmp = HotkeyBinding::CompareForSort(a.hotkey, b.hotkey);
            return desc ? (cmp > 0) : (cmp < 0);
        });
    } else if (sortBy == CustomSortModes::Hotkey) {
        std::sort(order.begin(), order.end(), [&](size_t ia, size_t ib) {
            const auto& a = cfg.customHotkeys[ia];
            const auto& b = cfg.customHotkeys[ib];
            bool aValid = a.hotkey.IsValid();
            bool bValid = b.hotkey.IsValid();
            if (!aValid && !bValid) return CompareLocalizedIgnoreCase(a.name, b.name) < 0;
            if (!aValid) return false;
            if (!bValid) return true;
            int cmp = HotkeyBinding::CompareForSort(a.hotkey, b.hotkey);
            if (cmp == 0) return CompareLocalizedIgnoreCase(a.name, b.name) < 0;
            return desc ? (cmp > 0) : (cmp < 0);
        });
    }

    customRows_.clear();
    customRows_.reserve(order.size());
    for (size_t idx : order) {
        const auto& e = cfg.customHotkeys[idx];
        CustomRowVM vm;
        vm.configIndex = idx;
        vm.id = e.id;
        vm.name = e.name;
        vm.kindLabel = TargetKinds::GetDisplayLabel(e.kind);
        vm.subtitle = e.Subtitle();
        vm.hotkeyDisplay = e.hotkey.DisplayText();
        vm.initial = e.NameInitial();
        vm.iconKey = e.target + L"|" + e.iconPath + L"|" + IntToWStr(e.iconIndex);
        vm.iconPath = e.iconPath;
        vm.iconIndex = e.iconIndex;
        vm.target = e.target;
        vm.aumid = e.appUserModelId;
        vm.enabled = e.enabled;

        auto itErr = regErrs.find(L"custom:" + e.id);
        if (itErr != regErrs.end()) vm.errorMessage = itErr->second;
        customRows_.push_back(std::move(vm));
    }

    builtInRows_.clear();
    builtInRows_.reserve(cfg.builtInActions.size());
    for (size_t i = 0; i < cfg.builtInActions.size(); ++i) {
        const auto& act = cfg.builtInActions[i];
        BuiltInRowVM vm;
        vm.configIndex = i;
        vm.actionId = act.actionId;
        vm.title = AppConfig::GetBuiltInTitle(act.actionId);
        vm.description = AppConfig::GetBuiltInDescription(act.actionId);
        vm.hotkeyDisplay = act.hotkey.DisplayText();
        vm.enabled = act.enabled;

        if (act.actionId == BuiltInActionIds::WindowTwoThirds) {
            vm.fracNum = L"2";
            vm.fracDen = L"3";
        } else if (act.actionId == BuiltInActionIds::WindowThreeQuarters) {
            vm.fracNum = L"3";
            vm.fracDen = L"4";
        } else if (act.actionId == BuiltInActionIds::VolumeDown) {
            vm.iconGlyph = L"\uE993";
        } else if (act.actionId == BuiltInActionIds::VolumeUp) {
            vm.iconGlyph = L"\uE767";
        } else {
            vm.iconGlyph = L"\uE713";
        }

        auto itErr = regErrs.find(L"builtin:" + act.actionId);
        if (itErr != regErrs.end()) vm.errorMessage = itErr->second;
        builtInRows_.push_back(std::move(vm));
    }

    hadRegistrationErrors_ = hasErrors;
    rowsDirty_ = false;

    if (!chromeValid_ || lastChromePaused_ != cachedPaused_ || lastChromeImporting_ != importingYaml_) {
        ComputeStaticChrome();
    }
    LayoutBody();
    if (hwnd_ && IsVisible()) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::ComputeStaticChrome() {
    float w = 780.0f * scale_;
    float h = 640.0f * scale_;
    if (hwnd_) {
        RECT cr{};
        GetClientRect(hwnd_, &cr);
        if (cr.right > cr.left && cr.bottom > cr.top) {
            w = static_cast<float>(cr.right - cr.left);
            h = static_cast<float>(cr.bottom - cr.top);
        }
    }
    if (chromeValid_ && lastChromeW_ == w && lastChromeH_ == h && lastChromeDpi_ == dpi_ &&
        lastChromePaused_ == cachedPaused_ && lastChromeImporting_ == importingYaml_) {
        return;
    }
    if (lastChromeDpi_ != dpi_) pillWidthCache_.clear();
    lastChromeW_ = w;
    lastChromeH_ = h;
    lastChromeDpi_ = dpi_;
    lastChromePaused_ = cachedPaused_;
    lastChromeImporting_ = importingYaml_;
    chromeValid_ = true;
    if (canvas_.Width() == 0) canvas_.Resize(16, 16);

    float s = scale_;
    float headerH = 74.0f * s;
    float footerH = 54.0f * s;

    rcHeader_ = RectF{ 0.0f, 0.0f, w, headerH };
    rcFooter_ = RectF{ 0.0f, h - footerH, w, footerH };
    rcBody_ = RectF{ 0.0f, headerH, w, std::max(40.0f * s, h - headerH - footerH) };
    rcScrollTrack_ = RectF{ w - 10.0f * s, rcBody_.y + 4.0f * s, 7.0f * s, rcBody_.h - 8.0f * s };

    // Header right buttons
    float padX = 22.0f * s;
    const wchar_t* addText = AppBranding::T(L"\uFF0B \u6DFB\u52A0\u5FEB\u6377\u952E", L"+ Add Hotkey");
    SIZE addSz = canvas_.MeasureText(addText, fonts_.Get(FontKind::UiSemiBold, 13.0f, dpi_));
    float addW = addSz.cx + 28.0f * s;
    float addH = 34.0f * s;
    rcAddBtn_ = RectF{ w - padX - addW, (headerH - addH) * 0.5f, addW, addH };

    const wchar_t* statusText = cachedPaused_
        ? AppBranding::T(L"\u5DF2\u6682\u505C\uFF08\u70B9\u51FB\u6062\u590D\uFF09", L"Paused (click to resume)")
        : AppBranding::T(L"\u70ED\u952E\u8FD0\u884C\u4E2D", L"Hotkeys Active");
    SIZE stSz = canvas_.MeasureText(statusText, fonts_.Get(FontKind::UiSemiBold, 12.0f, dpi_));
    float pillW = stSz.cx + 36.0f * s;
    float pillH = 28.0f * s;
    rcPausePill_ = RectF{ rcAddBtn_.x - 10.0f * s - pillW, (headerH - pillH) * 0.5f, pillW, pillH };

    // Footer left toggles
    HFONT fToggle = fonts_.Get(FontKind::UiRegular, 12.5f, dpi_);
    float fx = padX;
    float fy = rcFooter_.y + (footerH - 22.0f * s) * 0.5f;
    auto placeToggle = [&](const wchar_t* lbl) -> RectF {
        SIZE sz = canvas_.MeasureText(lbl, fToggle);
        float tw = 38.0f * s + 8.0f * s + sz.cx;
        RectF r{ fx, fy, tw, 22.0f * s };
        fx += tw + 16.0f * s;
        return r;
    };
    rcAutoStart_ = placeToggle(AppBranding::T(L"\u5F00\u673A\u81EA\u542F\u52A8", L"Auto-start"));
    rcStartMin_ = placeToggle(AppBranding::T(L"\u542F\u52A8\u76F4\u63A5\u5230\u6258\u76D8", L"Start to tray"));
    rcVolumeOsd_ = placeToggle(AppBranding::T(L"\u97F3\u91CF\u6D6E\u5C42\u63D0\u793A", L"Volume OSD"));

    // Footer right buttons
    HFONT fBtn = fonts_.Get(FontKind::UiRegular, 12.0f, dpi_);
    float fBtnH = 28.0f * s;
    float fBtnY = rcFooter_.y + (footerH - fBtnH) * 0.5f;
    float rx = w - padX;
    auto placeRightBtn = [&](const wchar_t* lbl) -> RectF {
        SIZE sz = canvas_.MeasureText(lbl, fBtn);
        float bw = sz.cx + 22.0f * s;
        rx -= bw;
        RectF r{ rx, fBtnY, bw, fBtnH };
        rx -= 8.0f * s;
        return r;
    };
    rcConfigDirBtn_ = placeRightBtn(AppBranding::T(L"\u914D\u7F6E\u76EE\u5F55", L"Config Dir"));
    rcExportBtn_ = placeRightBtn(AppBranding::T(L"\u5BFC\u51FA YAML", L"Export"));
    const wchar_t* impLbl = importingYaml_
        ? AppBranding::T(L"\u5BFC\u5165\u4E2D...", L"Importing...")
        : AppBranding::T(L"\u5BFC\u5165 YAML", L"Import");
    rcImportBtn_ = placeRightBtn(impLbl);
}

void MainWindow::LayoutBody() {
    float s = scale_;
    float padX = 22.0f * s;
    float bodyW = rcBody_.w - padX * 2.0f - 4.0f * s;
    float y = 18.0f * s;

    // Section 1 header + sort pills
    rcCustomHeader_ = RectF{ padX, y, bodyW, 24.0f * s };
    if (customRows_.size() > 1) {
        const auto& cfg = app_.Config();
        std::wstring arrow = cfg.customSortDescending ? L" \u2193" : L" \u2191";
        std::wstring hkLabel = AppBranding::T(L"\u6309\u5FEB\u6377\u952E", L"Hotkey");
        if (cfg.customSortBy == CustomSortModes::Hotkey) hkLabel += arrow;
        std::wstring nameLabel = AppBranding::T(L"\u6309\u540D\u79F0", L"Name");
        if (cfg.customSortBy == CustomSortModes::Name) nameLabel += arrow;

        HFONT sf = fonts_.Get(FontKind::UiSemiBold, 11.5f, dpi_);
        SIZE hkSz = canvas_.MeasureText(hkLabel, sf);
        SIZE nmSz = canvas_.MeasureText(nameLabel, sf);
        float sh = 24.0f * s;
        float hkw = hkSz.cx + 18.0f * s;
        float nmw = nmSz.cx + 18.0f * s;
        rcSortHotkey_ = RectF{ padX + bodyW - hkw, y, hkw, sh };
        rcSortName_ = RectF{ rcSortHotkey_.x - 6.0f * s - nmw, y, nmw, sh };
    } else {
        rcSortHotkey_ = {};
        rcSortName_ = {};
    }
    y += 34.0f * s;

    HFONT pillFont = fonts_.Get(FontKind::UiSemiBold, 12.0f, dpi_);
    auto measurePillW = [&](const std::wstring& txt) -> LONG {
        auto it = pillWidthCache_.find(txt);
        if (it != pillWidthCache_.end()) return it->second;
        LONG cx = canvas_.MeasureText(txt, pillFont).cx;
        pillWidthCache_.emplace(txt, cx);
        return cx;
    };

    if (customRows_.empty()) {
        float cardH = 128.0f * s;
        rcEmptyCard_ = RectF{ padX, y, bodyW, cardH };
        const wchar_t* btnLbl = AppBranding::T(L"\uFF0B \u6DFB\u52A0\u7B2C\u4E00\u4E2A\u5FEB\u6377\u952E", L"+ Add First Hotkey");
        SIZE bsz = canvas_.MeasureText(btnLbl, fonts_.Get(FontKind::UiRegular, 12.5f, dpi_));
        float bw = bsz.cx + 26.0f * s;
        float bh = 32.0f * s;
        rcEmptyAddBtn_ = RectF{ padX + (bodyW - bw) * 0.5f, y + cardH - 22.0f * s - bh, bw, bh };
        rcCustomCard_ = {};
        y += cardH + 22.0f * s;
    } else {
        rcEmptyCard_ = {};
        rcEmptyAddBtn_ = {};
        float cardTop = y;
        for (auto& row : customRows_) {
            float rh = (row.errorMessage.empty() ? 60.0f : 76.0f) * s;
            row.rowRect = RectF{ padX, y, bodyW, rh };

            float right = padX + bodyW - 14.0f * s;
            float iconBtnSz = 30.0f * s;
            float midY = y + rh * 0.5f;

            row.deleteRect = RectF{ right - iconBtnSz, midY - iconBtnSz * 0.5f, iconBtnSz, iconBtnSz };
            row.editRect = RectF{ row.deleteRect.x - 2.0f * s - iconBtnSz, midY - iconBtnSz * 0.5f, iconBtnSz, iconBtnSz };

            float togW = 38.0f * s;
            float togH = 21.0f * s;
            row.toggleRect = RectF{ row.editRect.x - 10.0f * s - togW, midY - togH * 0.5f, togW, togH };

            LONG hkW = measurePillW(row.hotkeyDisplay);
            float pillW = std::max(72.0f * s, hkW + 22.0f * s);
            float pillH = 27.0f * s;
            row.hotkeyRect = RectF{ row.toggleRect.x - 12.0f * s - pillW, midY - pillH * 0.5f, pillW, pillH };

            y += rh;
        }
        rcCustomCard_ = RectF{ padX, cardTop, bodyW, y - cardTop };
        y += 22.0f * s;
    }

    // Section 2 header
    rcBuiltInHeader_ = RectF{ padX, y, bodyW, 24.0f * s };
    y += 34.0f * s;

    float biTop = y;
    for (auto& row : builtInRows_) {
        float rh = (row.errorMessage.empty() ? 62.0f : 78.0f) * s;
        row.rowRect = RectF{ padX, y, bodyW, rh };

        float right = padX + bodyW - 16.0f * s;
        float midY = y + rh * 0.5f;
        float togW = 38.0f * s;
        float togH = 21.0f * s;
        row.toggleRect = RectF{ right - togW, midY - togH * 0.5f, togW, togH };

        SIZE hkSz = canvas_.MeasureText(row.hotkeyDisplay, pillFont);
        float pillW = std::max(72.0f * s, hkSz.cx + 22.0f * s);
        float pillH = 27.0f * s;
        row.hotkeyRect = RectF{ row.toggleRect.x - 14.0f * s - pillW, midY - pillH * 0.5f, pillW, pillH };

        y += rh;
    }
    rcBuiltInCard_ = RectF{ padX, biTop, bodyW, y - biTop };
    contentHeight_ = y + 20.0f * s;
    ClampScroll();
}

void MainWindow::ClampScroll() {
    maxScrollY_ = std::max(0.0f, contentHeight_ - rcBody_.h);
    scrollY_ = std::clamp(scrollY_, 0.0f, maxScrollY_);
    if (maxScrollY_ > 0.5f && contentHeight_ > 0.0f) {
        float thumbH = std::max(30.0f * scale_, rcScrollTrack_.h * (rcBody_.h / contentHeight_));
        float thumbY = rcScrollTrack_.y + (rcScrollTrack_.h - thumbH) * (scrollY_ / maxScrollY_);
        rcScrollThumb_ = RectF{ rcScrollTrack_.x, thumbY, rcScrollTrack_.w, thumbH };
    } else {
        rcScrollThumb_ = {};
    }
}

MainWindow::HitResult MainWindow::HitTest(float mx, float my) const {
    if (rcPausePill_.Contains(mx, my)) return { HitKind::PausePill, -1 };
    if (rcAddBtn_.Contains(mx, my)) return { HitKind::AddCustomBtn, -1 };

    if (rcAutoStart_.Contains(mx, my)) return { HitKind::FooterAutoStart, -1 };
    if (rcStartMin_.Contains(mx, my)) return { HitKind::FooterStartMin, -1 };
    if (rcVolumeOsd_.Contains(mx, my)) return { HitKind::FooterVolumeOsd, -1 };
    if (rcImportBtn_.Contains(mx, my)) return { HitKind::FooterImportYaml, -1 };
    if (rcExportBtn_.Contains(mx, my)) return { HitKind::FooterExportYaml, -1 };
    if (rcConfigDirBtn_.Contains(mx, my)) return { HitKind::FooterOpenConfigDir, -1 };

    if (rcBody_.Contains(mx, my)) {
        if (maxScrollY_ > 0.5f && rcScrollTrack_.Contains(mx, my)) {
            return { HitKind::ScrollThumb, -1 };
        }
        float by = my - rcBody_.y + scrollY_;
        if (customRows_.size() > 1) {
            if (rcSortName_.Contains(mx, by)) return { HitKind::SortByName, -1 };
            if (rcSortHotkey_.Contains(mx, by)) return { HitKind::SortByHotkey, -1 };
        }
        if (customRows_.empty() && rcEmptyAddBtn_.Contains(mx, by)) {
            return { HitKind::EmptyAddBtn, -1 };
        }
        for (size_t i = 0; i < customRows_.size(); ++i) {
            const auto& r = customRows_[i];
            if (!r.rowRect.Contains(mx, by)) continue;
            if (r.hotkeyRect.Contains(mx, by)) return { HitKind::CustomHotkeyPill, static_cast<int>(i) };
            if (r.toggleRect.Contains(mx, by)) return { HitKind::CustomToggle, static_cast<int>(i) };
            if (r.editRect.Contains(mx, by)) return { HitKind::CustomEdit, static_cast<int>(i) };
            if (r.deleteRect.Contains(mx, by)) return { HitKind::CustomDelete, static_cast<int>(i) };
        }
        for (size_t i = 0; i < builtInRows_.size(); ++i) {
            const auto& r = builtInRows_[i];
            if (!r.rowRect.Contains(mx, by)) continue;
            if (r.hotkeyRect.Contains(mx, by)) return { HitKind::BuiltInHotkeyPill, static_cast<int>(i) };
            if (r.toggleRect.Contains(mx, by)) return { HitKind::BuiltInToggle, static_cast<int>(i) };
        }
    }
    return {};
}

void MainWindow::RenderToCanvas() {
    int w = static_cast<int>(std::lround(rcHeader_.w));
    int h = static_cast<int>(std::lround(rcFooter_.Bottom()));
    if (hwnd_) {
        RECT cr{};
        GetClientRect(hwnd_, &cr);
        if (cr.right > cr.left && cr.bottom > cr.top) {
            w = cr.right - cr.left;
            h = cr.bottom - cr.top;
        }
    }
    if (!canvas_.Resize(w, h)) return;

    const auto& pal = ThemeService::Palette();
    bool isDark = ThemeService::IsDark();
    float s = scale_;

    canvas_.Clear(pal.windowBg);

    // ==================== BODY (clipped to rcBody_) ====================
    canvas_.SetClip(static_cast<int>(rcBody_.x), static_cast<int>(rcBody_.y),
                    static_cast<int>(rcBody_.w), static_cast<int>(rcBody_.h));

    auto toScreen = [&](const RectF& r) -> RectF {
        return RectF{ r.x, r.y + rcBody_.y - scrollY_, r.w, r.h };
    };

    // Section 1 header
    {
        RectF hdr = toScreen(rcCustomHeader_);
        const wchar_t* secTitle = AppBranding::T(L"\u5E94\u7528\u4E0E\u6587\u4EF6\u5FEB\u6377\u952E", L"App & File Hotkeys");
        HFONT secFont = fonts_.Get(FontKind::UiSemiBold, 13.5f, dpi_);
        SIZE secSz = canvas_.MeasureText(secTitle, secFont);
        RECT tRc{ static_cast<LONG>(hdr.x), static_cast<LONG>(hdr.y), static_cast<LONG>(hdr.x + secSz.cx + 4), static_cast<LONG>(hdr.Bottom()) };
        canvas_.DrawTextClearType(secTitle, secFont, pal.textSecondary, tRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        std::wstring countStr = AppBranding::IsSimplifiedChinese()
            ? (UIntToWStr(customRows_.size()) + L" \u9879")
            : (UIntToWStr(customRows_.size()) + (customRows_.size() == 1 ? L" item" : L" items"));
        RECT cRc{ static_cast<LONG>(hdr.x + secSz.cx + 8.0f * s), static_cast<LONG>(hdr.y + 1.0f * s),
                  static_cast<LONG>(hdr.x + secSz.cx + 100.0f * s), static_cast<LONG>(hdr.Bottom()) };
        canvas_.DrawTextClearType(countStr, fonts_.Get(FontKind::UiRegular, 12.0f, dpi_), pal.textTertiary,
                                  cRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        if (customRows_.size() > 1) {
            const auto& cfg = app_.Config();
            std::wstring arrow = cfg.customSortDescending ? L" \u2193" : L" \u2191";
            RectF sn = toScreen(rcSortName_);
            RectF sh = toScreen(rcSortHotkey_);

            const wchar_t* sortLbl = AppBranding::T(L"\u6392\u5E8F\uFF1A", L"Sort:");
            RECT slRc{ static_cast<LONG>(sn.x - 56.0f * s), static_cast<LONG>(hdr.y),
                       static_cast<LONG>(sn.x - 6.0f * s), static_cast<LONG>(hdr.Bottom()) };
            canvas_.DrawTextClearType(sortLbl, fonts_.Get(FontKind::UiRegular, 11.5f, dpi_), pal.textTertiary,
                                      slRc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

            auto drawSortPill = [&](const RectF& rc, std::wstring base, bool active, bool hov) {
                if (active) base += arrow;
                Color bg = active ? pal.accentSoft : pal.subtleSurface;
                if (hov) bg = bg.WithAlpha(215);
                canvas_.FillRoundedRect(rc.x, rc.y, rc.w, rc.h, 10.0f * s, bg);
                canvas_.DrawTextClearType(base,
                                          fonts_.Get(active ? FontKind::UiSemiBold : FontKind::UiRegular, 11.5f, dpi_),
                                          active ? pal.accentText : pal.textSecondary,
                                          rc.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            };
            drawSortPill(sn, AppBranding::T(L"\u6309\u540D\u79F0", L"Name"),
                         cfg.customSortBy == CustomSortModes::Name, hovered_.kind == HitKind::SortByName);
            drawSortPill(sh, AppBranding::T(L"\u6309\u5FEB\u6377\u952E", L"Hotkey"),
                         cfg.customSortBy == CustomSortModes::Hotkey, hovered_.kind == HitKind::SortByHotkey);
        }
    }

    // Custom rows OR Empty card
    if (customRows_.empty()) {
        RectF card = toScreen(rcEmptyCard_);
        canvas_.FillRoundedRect(card.x, card.y, card.w, card.h, 12.0f * s, pal.surface);
        canvas_.StrokeRoundedRect(card.x, card.y, card.w, card.h, 12.0f * s, 1.0f * s, pal.border);

        RECT etRc{ static_cast<LONG>(card.x + 16.0f * s), static_cast<LONG>(card.y + 22.0f * s),
                   static_cast<LONG>(card.Right() - 16.0f * s), static_cast<LONG>(card.y + 44.0f * s) };
        canvas_.DrawTextClearType(AppBranding::T(L"\u8FD8\u6CA1\u6709\u81EA\u5B9A\u4E49\u5E94\u7528\u5FEB\u6377\u952E",
                                                 L"No custom app hotkeys yet"),
                                  fonts_.Get(FontKind::UiSemiBold, 14.0f, dpi_), pal.textPrimary,
                                  etRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        RECT edRc{ static_cast<LONG>(card.x + 20.0f * s), static_cast<LONG>(card.y + 48.0f * s),
                   static_cast<LONG>(card.Right() - 20.0f * s), static_cast<LONG>(card.y + 68.0f * s) };
        canvas_.DrawTextClearType(
            AppBranding::T(L"\u652F\u6301\u5F00\u59CB\u83DC\u5355\u7A0B\u5E8F\u3001Edge / Chrome PWA \u4EE5\u53CA\u4EFB\u610F\u672C\u5730\u6587\u4EF6\uFF0C\u5DF2\u6253\u5F00\u65F6\u81EA\u52A8\u5207\u6362\u5230\u5BF9\u5E94\u7A97\u53E3",
                           L"Supports Start Menu apps, Edge / Chrome PWAs, and local files \u2014 switches to existing windows automatically"),
            fonts_.Get(FontKind::UiRegular, 12.0f, dpi_), pal.textSecondary,
            edRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        RectF btn = toScreen(rcEmptyAddBtn_);
        bool hov = (hovered_.kind == HitKind::EmptyAddBtn);
        canvas_.FillRoundedRect(btn.x, btn.y, btn.w, btn.h, 7.0f * s, hov ? pal.surfaceHover : pal.subtleSurface);
        canvas_.StrokeRoundedRect(btn.x, btn.y, btn.w, btn.h, 7.0f * s, 1.0f * s, hov ? pal.borderStrong : pal.border);
        canvas_.DrawTextClearType(AppBranding::T(L"\uFF0B \u6DFB\u52A0\u7B2C\u4E00\u4E2A\u5FEB\u6377\u952E", L"+ Add First Hotkey"),
                                  fonts_.Get(FontKind::UiRegular, 12.5f, dpi_), pal.textPrimary,
                                  btn.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    } else {
        RectF card = toScreen(rcCustomCard_);
        canvas_.FillRoundedRect(card.x, card.y, card.w, card.h, 12.0f * s, pal.surface);

        int iconPx = static_cast<int>(std::lround(26.0f * s));
        HFONT nameFont = fonts_.Get(FontKind::UiSemiBold, 13.5f, dpi_);
        HFONT kindFont = fonts_.Get(FontKind::UiRegular, 10.5f, dpi_);
        HFONT subFont = fonts_.Get(FontKind::UiRegular, 11.5f, dpi_);
        HFONT pillFont = fonts_.Get(FontKind::UiSemiBold, 12.0f, dpi_);
        HFONT mdlFont = fonts_.Get(FontKind::Mdl2, 13.0f, dpi_);

        for (size_t i = 0; i < customRows_.size(); ++i) {
            const auto& r = customRows_[i];
            RectF rr = toScreen(r.rowRect);
            if (rr.Bottom() < rcBody_.y || rr.y > rcBody_.Bottom()) continue;

            if (i > 0) {
                canvas_.FillRect(rr.x + 1.0f * s, rr.y, rr.w - 2.0f * s, std::max(1.0f, s), pal.border);
            }

            // Icon
            float iconX = rr.x + 14.0f * s;
            float iconY = rr.y + (rr.h - 28.0f * s) * 0.5f;
            const IconBitmap* bmp = iconLoader_
                ? iconLoader_->GetOrRequest(r.iconKey, r.iconPath, r.iconIndex, r.target, r.aumid, isDark, iconPx)
                : nullptr;
            if (bmp && bmp->IsValid()) {
                canvas_.BlitPremul(*bmp, static_cast<int>(std::lround(iconX + 1.0f * s)),
                                   static_cast<int>(std::lround(iconY + 1.0f * s)), iconPx, iconPx);
            } else {
                canvas_.FillRoundedRect(iconX, iconY, 28.0f * s, 28.0f * s, 7.0f * s, pal.subtleSurface);
                RECT iRc{ static_cast<LONG>(iconX), static_cast<LONG>(iconY),
                          static_cast<LONG>(iconX + 28.0f * s), static_cast<LONG>(iconY + 28.0f * s) };
                canvas_.DrawTextClearType(r.initial, fonts_.Get(FontKind::UiSemiBold, 12.5f, dpi_),
                                          pal.accentText, iRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }

            // Right controls
            RectF hkRc = toScreen(r.hotkeyRect);
            bool hkHov = (hovered_.kind == HitKind::CustomHotkeyPill && hovered_.index == static_cast<int>(i));
            canvas_.FillRoundedRect(hkRc.x, hkRc.y, hkRc.w, hkRc.h, 6.0f * s, hkHov ? pal.accentSoft : pal.keycapBg);
            canvas_.StrokeRoundedRect(hkRc.x, hkRc.y, hkRc.w, hkRc.h, 6.0f * s, 1.0f * s, hkHov ? pal.accent : pal.keycapBorder);
            canvas_.DrawTextClearType(r.hotkeyDisplay, pillFont, hkHov ? pal.accentText : pal.textPrimary,
                                      hkRc.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            RectF togRc = toScreen(r.toggleRect);
            bool togHov = (hovered_.kind == HitKind::CustomToggle && hovered_.index == static_cast<int>(i));
            canvas_.DrawToggleSwitch(togRc.x, togRc.y, s, r.enabled, togHov, true, pal);

            RectF edRc = toScreen(r.editRect);
            bool edHov = (hovered_.kind == HitKind::CustomEdit && hovered_.index == static_cast<int>(i));
            if (edHov) canvas_.FillRoundedRect(edRc.x, edRc.y, edRc.w, edRc.h, 6.0f * s, pal.subtleSurface);
            canvas_.DrawTextClearType(L"\uE70F", mdlFont, edHov ? pal.textPrimary : pal.textSecondary,
                                      edRc.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            RectF delRc = toScreen(r.deleteRect);
            bool delHov = (hovered_.kind == HitKind::CustomDelete && hovered_.index == static_cast<int>(i));
            if (delHov) canvas_.FillRoundedRect(delRc.x, delRc.y, delRc.w, delRc.h, 6.0f * s, pal.dangerSoft);
            canvas_.DrawTextClearType(L"\uE74D", mdlFont, delHov ? pal.danger : pal.textSecondary,
                                      delRc.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            // Title + Kind badge + Subtitle + Error
            float textX = iconX + 42.0f * s;
            float textRight = hkRc.x - 12.0f * s;
            SIZE kSz = canvas_.MeasureText(r.kindLabel, kindFont);
            float badgeW = kSz.cx + 12.0f * s;
            float badgeH = 18.0f * s;

            SIZE nSz = canvas_.MeasureText(r.name, nameFont);
            float maxNameW = std::min(220.0f * s, std::max(40.0f * s, textRight - textX - badgeW - 10.0f * s));
            float actualNameW = std::min(static_cast<float>(nSz.cx) + 2.0f, maxNameW);

            float topY = rr.y + (r.errorMessage.empty() ? 11.0f : 9.0f) * s;
            RECT nRc{ static_cast<LONG>(textX), static_cast<LONG>(topY),
                      static_cast<LONG>(textX + actualNameW), static_cast<LONG>(topY + 20.0f * s) };
            canvas_.DrawTextClearType(r.name, nameFont, pal.textPrimary, nRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

            float bx = textX + actualNameW + 8.0f * s;
            float by = topY + 1.0f * s;
            canvas_.FillRoundedRect(bx, by, badgeW, badgeH, 4.0f * s, pal.subtleSurface);
            RECT bRc{ static_cast<LONG>(bx), static_cast<LONG>(by), static_cast<LONG>(bx + badgeW), static_cast<LONG>(by + badgeH) };
            canvas_.DrawTextClearType(r.kindLabel, kindFont, pal.textSecondary, bRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            RECT sRc{ static_cast<LONG>(textX), static_cast<LONG>(topY + 21.0f * s),
                      static_cast<LONG>(textRight), static_cast<LONG>(topY + 39.0f * s) };
            canvas_.DrawTextClearType(r.subtitle, subFont, pal.textTertiary, sRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

            if (!r.errorMessage.empty()) {
                RECT eRc{ static_cast<LONG>(textX), static_cast<LONG>(topY + 41.0f * s),
                          static_cast<LONG>(textRight), static_cast<LONG>(topY + 57.0f * s) };
                canvas_.DrawTextClearType(r.errorMessage, fonts_.Get(FontKind::UiRegular, 11.0f, dpi_),
                                          pal.warning, eRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            }
        }
        canvas_.StrokeRoundedRect(card.x, card.y, card.w, card.h, 12.0f * s, 1.0f * s, pal.border);
    }

    // Section 2 header
    {
        RectF hdr = toScreen(rcBuiltInHeader_);
        canvas_.DrawTextClearType(AppBranding::T(L"\u5185\u7F6E\u7A97\u53E3\u4E0E\u97F3\u91CF\u5FEB\u6377\u952E",
                                                 L"Built-in Window & Volume Hotkeys"),
                                  fonts_.Get(FontKind::UiSemiBold, 13.5f, dpi_), pal.textSecondary,
                                  hdr.ToRect(), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        canvas_.DrawTextClearType(AppBranding::T(L"\u70B9\u51FB\u5FEB\u6377\u952E\u80F6\u56CA\u53EF\u81EA\u5B9A\u4E49\u4FEE\u6539",
                                                 L"Click any hotkey pill to customize"),
                                  fonts_.Get(FontKind::UiRegular, 11.5f, dpi_), pal.textTertiary,
                                  hdr.ToRect(), DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    // Built-in card
    {
        RectF card = toScreen(rcBuiltInCard_);
        canvas_.FillRoundedRect(card.x, card.y, card.w, card.h, 12.0f * s, pal.surface);

        HFONT titleFont = fonts_.Get(FontKind::UiSemiBold, 13.5f, dpi_);
        HFONT descFont = fonts_.Get(FontKind::UiRegular, 11.5f, dpi_);
        HFONT pillFont = fonts_.Get(FontKind::UiSemiBold, 12.0f, dpi_);
        HFONT mdlFont = fonts_.Get(FontKind::Mdl2, 14.0f, dpi_);
        HFONT numFont = fonts_.Get(FontKind::UiSemiBold, 10.5f, dpi_);
        HFONT denFont = fonts_.Get(FontKind::UiSemiBold, 10.0f, dpi_);

        for (size_t i = 0; i < builtInRows_.size(); ++i) {
            const auto& r = builtInRows_[i];
            RectF rr = toScreen(r.rowRect);
            if (rr.Bottom() < rcBody_.y || rr.y > rcBody_.Bottom()) continue;

            if (i > 0) {
                canvas_.FillRect(rr.x + 1.0f * s, rr.y, rr.w - 2.0f * s, std::max(1.0f, s), pal.border);
            }

            // Icon badge (30x30)
            float bx = rr.x + 16.0f * s;
            float by = rr.y + (rr.h - 30.0f * s) * 0.5f;
            float bsz = 30.0f * s;

            if (r.fracNum && r.fracDen) {
                canvas_.FillRoundedRect(bx, by, bsz, bsz, 8.0f * s, pal.fractionBadgeBg);
                canvas_.StrokeRoundedRect(bx, by, bsz, bsz, 8.0f * s, 1.0f * s, pal.fractionBadgeBorder);

                RECT numRc{ static_cast<LONG>(bx + 4.5f * s), static_cast<LONG>(by + 2.0f * s),
                            static_cast<LONG>(bx + 16.0f * s), static_cast<LONG>(by + 16.0f * s) };
                canvas_.DrawTextClearType(r.fracNum, numFont, pal.fractionNumerator, numRc, DT_LEFT | DT_TOP | DT_SINGLELINE);

                canvas_.DrawLineAA(bx + 18.5f * s, by + 6.5f * s, bx + 9.5f * s, by + 21.5f * s,
                                   1.1f * s, pal.fractionSlash);

                RECT denRc{ static_cast<LONG>(bx + 12.0f * s), static_cast<LONG>(by + 13.0f * s),
                            static_cast<LONG>(bx + bsz - 4.5f * s), static_cast<LONG>(by + bsz - 2.0f * s) };
                canvas_.DrawTextClearType(r.fracDen, denFont, pal.fractionDenominator, denRc, DT_RIGHT | DT_BOTTOM | DT_SINGLELINE);
            } else {
                canvas_.FillRoundedRect(bx, by, bsz, bsz, 8.0f * s, pal.accentSoft);
                RECT gRc{ static_cast<LONG>(bx), static_cast<LONG>(by),
                          static_cast<LONG>(bx + bsz), static_cast<LONG>(by + bsz) };
                canvas_.DrawTextClearType(r.iconGlyph, mdlFont, pal.accentText, gRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }

            // Right controls
            RectF hkRc = toScreen(r.hotkeyRect);
            bool hkHov = (hovered_.kind == HitKind::BuiltInHotkeyPill && hovered_.index == static_cast<int>(i));
            canvas_.FillRoundedRect(hkRc.x, hkRc.y, hkRc.w, hkRc.h, 6.0f * s, hkHov ? pal.accentSoft : pal.keycapBg);
            canvas_.StrokeRoundedRect(hkRc.x, hkRc.y, hkRc.w, hkRc.h, 6.0f * s, 1.0f * s, hkHov ? pal.accent : pal.keycapBorder);
            canvas_.DrawTextClearType(r.hotkeyDisplay, pillFont, hkHov ? pal.accentText : pal.textPrimary,
                                      hkRc.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            RectF togRc = toScreen(r.toggleRect);
            bool togHov = (hovered_.kind == HitKind::BuiltInToggle && hovered_.index == static_cast<int>(i));
            canvas_.DrawToggleSwitch(togRc.x, togRc.y, s, r.enabled, togHov, true, pal);

            // Title + Description + Error
            float textX = bx + 44.0f * s;
            float textRight = hkRc.x - 12.0f * s;
            float topY = rr.y + (r.errorMessage.empty() ? 12.0f : 10.0f) * s;

            RECT tRc{ static_cast<LONG>(textX), static_cast<LONG>(topY),
                      static_cast<LONG>(textRight), static_cast<LONG>(topY + 20.0f * s) };
            canvas_.DrawTextClearType(r.title, titleFont, pal.textPrimary, tRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

            RECT dRc{ static_cast<LONG>(textX), static_cast<LONG>(topY + 21.0f * s),
                      static_cast<LONG>(textRight), static_cast<LONG>(topY + 39.0f * s) };
            canvas_.DrawTextClearType(r.description, descFont, pal.textSecondary, dRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

            if (!r.errorMessage.empty()) {
                RECT eRc{ static_cast<LONG>(textX), static_cast<LONG>(topY + 41.0f * s),
                          static_cast<LONG>(textRight), static_cast<LONG>(topY + 57.0f * s) };
                canvas_.DrawTextClearType(r.errorMessage, fonts_.Get(FontKind::UiRegular, 11.0f, dpi_),
                                          pal.warning, eRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            }
        }
        canvas_.StrokeRoundedRect(card.x, card.y, card.w, card.h, 12.0f * s, 1.0f * s, pal.border);
    }

    // Body Scrollbar
    if (maxScrollY_ > 0.5f && rcScrollThumb_.h > 0.0f) {
        uint8_t alpha = (hovered_.kind == HitKind::ScrollThumb || draggingThumb_) ? 240 : 165;
        canvas_.FillRoundedRect(rcScrollThumb_.x + 1.0f * s, rcScrollThumb_.y,
                                5.0f * s, rcScrollThumb_.h, 2.5f * s, pal.borderStrong.WithAlpha(alpha));
    }

    canvas_.ResetClip();

    // ==================== HEADER BAR ====================
    canvas_.FillRect(rcHeader_.x, rcHeader_.y, rcHeader_.w, rcHeader_.h, pal.surface);
    canvas_.FillRect(rcHeader_.x, rcHeader_.Bottom() - std::max(1.0f, s), rcHeader_.w, std::max(1.0f, s), pal.border);

    {
        float padX = 22.0f * s;
        const wchar_t* appTitle = AppBranding::DisplayName();
        HFONT titleFont = fonts_.Get(FontKind::UiSemiBold, 19.0f, dpi_);
        SIZE tSz = canvas_.MeasureText(appTitle, titleFont);
        RECT tRc{ static_cast<LONG>(padX), static_cast<LONG>(14.0f * s),
                  static_cast<LONG>(padX + tSz.cx + 4), static_cast<LONG>(42.0f * s) };
        canvas_.DrawTextClearType(appTitle, titleFont, pal.textPrimary, tRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        if (AppBranding::IsSimplifiedChinese()) {
            HFONT bFont = fonts_.Get(FontKind::UiSemiBold, 11.5f, dpi_);
            SIZE bSz = canvas_.MeasureText(L"KeyVoke", bFont);
            float bx = padX + tSz.cx + 8.0f * s;
            float bw = bSz.cx + 14.0f * s;
            float bh = 20.0f * s;
            float by = 18.0f * s;
            canvas_.FillRoundedRect(bx, by, bw, bh, 6.0f * s, pal.accentSoft);
            RECT bRc{ static_cast<LONG>(bx), static_cast<LONG>(by), static_cast<LONG>(bx + bw), static_cast<LONG>(by + bh) };
            canvas_.DrawTextClearType(L"KeyVoke", bFont, pal.accentText, bRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }

        RECT tagRc{ static_cast<LONG>(padX), static_cast<LONG>(43.0f * s),
                    static_cast<LONG>(rcPausePill_.x - 10.0f * s), static_cast<LONG>(62.0f * s) };
        canvas_.DrawTextClearType(
            AppBranding::T(L"\u5168\u5C40\u5FEB\u6377\u952E \u00B7 \u5E94\u7528\u901F\u542F \u00B7 \u7A97\u53E3\u4E0E\u97F3\u91CF\u63A7\u5236",
                           L"Global Hotkeys \u00B7 Instant App Switcher \u00B7 Window & Volume Control"),
            fonts_.Get(FontKind::UiRegular, 12.0f, dpi_), pal.textSecondary,
            tagRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        // Status pill
        Color pBg = cachedPaused_ ? pal.warningSoft : pal.successSoft;
        Color pFg = cachedPaused_ ? pal.warning : pal.success;
        if (hovered_.kind == HitKind::PausePill) pBg = pBg.WithAlpha(210);
        canvas_.FillRoundedRect(rcPausePill_.x, rcPausePill_.y, rcPausePill_.w, rcPausePill_.h, 14.0f * s, pBg);
        canvas_.FillCircle(rcPausePill_.x + 15.0f * s, rcPausePill_.y + rcPausePill_.h * 0.5f, 3.5f * s, pFg);
        RECT stRc{ static_cast<LONG>(rcPausePill_.x + 24.0f * s), static_cast<LONG>(rcPausePill_.y),
                   static_cast<LONG>(rcPausePill_.Right() - 10.0f * s), static_cast<LONG>(rcPausePill_.Bottom()) };
        canvas_.DrawTextClearType(
            cachedPaused_ ? AppBranding::T(L"\u5DF2\u6682\u505C\uFF08\u70B9\u51FB\u6062\u590D\uFF09", L"Paused (click to resume)")
                          : AppBranding::T(L"\u70ED\u952E\u8FD0\u884C\u4E2D", L"Hotkeys Active"),
            fonts_.Get(FontKind::UiSemiBold, 12.0f, dpi_), pFg, stRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        // Primary Add Button
        Color addBg = (hovered_.kind == HitKind::AddCustomBtn) ? pal.accentHover : pal.accent;
        canvas_.FillRoundedRect(rcAddBtn_.x, rcAddBtn_.y, rcAddBtn_.w, rcAddBtn_.h, 8.0f * s, addBg);
        canvas_.DrawTextClearType(AppBranding::T(L"\uFF0B \u6DFB\u52A0\u5FEB\u6377\u952E", L"+ Add Hotkey"),
                                  fonts_.Get(FontKind::UiSemiBold, 13.0f, dpi_), Color(255, 255, 255),
                                  rcAddBtn_.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    // ==================== FOOTER BAR ====================
    canvas_.FillRect(rcFooter_.x, rcFooter_.y, rcFooter_.w, rcFooter_.h, pal.surface);
    canvas_.FillRect(rcFooter_.x, rcFooter_.y, rcFooter_.w, std::max(1.0f, s), pal.border);

    {
        HFONT fToggle = fonts_.Get(FontKind::UiRegular, 12.5f, dpi_);
        auto drawFooterToggle = [&](const RectF& rc, bool checked, bool hov, const wchar_t* lbl) {
            canvas_.DrawToggleSwitch(rc.x, rc.y, s, checked, hov, true, pal);
            RECT lRc{ static_cast<LONG>(rc.x + 46.0f * s), static_cast<LONG>(rc.y - 1.0f * s),
                      static_cast<LONG>(rc.Right() + 4.0f * s), static_cast<LONG>(rc.Bottom() + 1.0f * s) };
            canvas_.DrawTextClearType(lbl, fToggle, pal.textPrimary, lRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        };
        drawFooterToggle(rcAutoStart_, cachedAutoStart_, hovered_.kind == HitKind::FooterAutoStart,
                         AppBranding::T(L"\u5F00\u673A\u81EA\u542F\u52A8", L"Auto-start"));
        drawFooterToggle(rcStartMin_, cachedStartMin_, hovered_.kind == HitKind::FooterStartMin,
                         AppBranding::T(L"\u542F\u52A8\u76F4\u63A5\u5230\u6258\u76D8", L"Start to tray"));
        drawFooterToggle(rcVolumeOsd_, cachedVolumeOsd_, hovered_.kind == HitKind::FooterVolumeOsd,
                         AppBranding::T(L"\u97F3\u91CF\u6D6E\u5C42\u63D0\u793A", L"Volume OSD"));

        HFONT fBtn = fonts_.Get(FontKind::UiRegular, 12.0f, dpi_);
        auto drawFooterBtn = [&](const RectF& rc, bool hov, bool enabled, const wchar_t* lbl) {
            canvas_.FillRoundedRect(rc.x, rc.y, rc.w, rc.h, 7.0f * s,
                                    (hov && enabled) ? pal.surfaceHover : pal.subtleSurface);
            canvas_.StrokeRoundedRect(rc.x, rc.y, rc.w, rc.h, 7.0f * s, 1.0f * s,
                                      (hov && enabled) ? pal.borderStrong : pal.border);
            canvas_.DrawTextClearType(lbl, fBtn, enabled ? pal.textPrimary : pal.textTertiary,
                                      rc.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        };
        drawFooterBtn(rcImportBtn_, hovered_.kind == HitKind::FooterImportYaml, !importingYaml_,
                      importingYaml_ ? AppBranding::T(L"\u5BFC\u5165\u4E2D...", L"Importing...")
                                     : AppBranding::T(L"\u5BFC\u5165 YAML", L"Import"));
        drawFooterBtn(rcExportBtn_, hovered_.kind == HitKind::FooterExportYaml, true,
                      AppBranding::T(L"\u5BFC\u51FA YAML", L"Export"));
        drawFooterBtn(rcConfigDirBtn_, hovered_.kind == HitKind::FooterOpenConfigDir, true,
                      AppBranding::T(L"\u914D\u7F6E\u76EE\u5F55", L"Config Dir"));
    }

    // ==================== HOVER TOOLTIP ====================
    if (tooltipVisible_) {
        if (const wchar_t* tip = GetTooltipText(hovered_)) {
            HFONT tipFont = fonts_.Get(FontKind::UiRegular, 11.5f, dpi_);
            SIZE tsz = canvas_.MeasureText(tip, tipFont);
            float padX = 10.0f * s;
            float padY = 5.0f * s;
            float tw = tsz.cx + padX * 2.0f;
            float th = tsz.cy + padY * 2.0f;
            float tx = std::clamp(hoverMouseX_ + 10.0f * s, 8.0f * s, static_cast<float>(w) - tw - 8.0f * s);
            float ty = hoverMouseY_ + 22.0f * s;
            if (ty + th > h - 8.0f * s) ty = std::max(8.0f * s, hoverMouseY_ - th - 8.0f * s);
            canvas_.FillRoundedRect(tx, ty, tw, th, 6.0f * s, pal.surface);
            canvas_.StrokeRoundedRect(tx, ty, tw, th, 6.0f * s, 1.0f * s, pal.borderStrong);
            RECT tr{ static_cast<LONG>(tx), static_cast<LONG>(ty), static_cast<LONG>(tx + tw), static_cast<LONG>(ty + th) };
            canvas_.DrawTextClearType(tip, tipFont, pal.textPrimary, tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    }
}

const wchar_t* MainWindow::GetTooltipText(const HitResult& hit) const {
    switch (hit.kind) {
        case HitKind::SortByName:
            return AppBranding::T(L"\u6309\u5E94\u7528\u540D\u79F0\u6392\u5E8F\uFF08\u518D\u6B21\u70B9\u51FB\u5207\u6362\u6B63/\u5012\u5E8F\uFF09",
                                  L"Sort by name (click again to reverse)");
        case HitKind::SortByHotkey:
            return AppBranding::T(L"\u6309\u5FEB\u6377\u952E\u6392\u5E8F\uFF1A\u4E24\u952E > \u4E09\u952E\uFF0CCtrl > Alt > Win\uFF08\u518D\u6B21\u70B9\u51FB\u5207\u6362\u6B63/\u5012\u5E8F\uFF09",
                                  L"Sort by hotkey (click again to reverse)");
        case HitKind::CustomHotkeyPill:
            return AppBranding::T(L"\u70B9\u51FB\u7F16\u8F91\u6B64\u9879", L"Click to edit");
        case HitKind::CustomEdit:
            return AppBranding::T(L"\u7F16\u8F91", L"Edit");
        case HitKind::CustomDelete:
            return AppBranding::T(L"\u5220\u9664", L"Delete");
        case HitKind::BuiltInHotkeyPill:
            return AppBranding::T(L"\u70B9\u51FB\u4FEE\u6539\u5FEB\u6377\u952E", L"Click to customize hotkey");
        default:
            return nullptr;
    }
}

void MainWindow::ToggleCustomSort(const wchar_t* mode) {
    auto& cfg = app_.Config();
    if (cfg.customSortBy == mode) {
        cfg.customSortDescending = !cfg.customSortDescending;
    } else {
        cfg.customSortBy = mode;
        cfg.customSortDescending = false;
    }
    ConfigService::Save(cfg);
    InvalidateRows();
    RefreshView();
}

void MainWindow::HandleAddCustom() {
    bool wasPaused = app_.Hotkeys().IsPaused();
    app_.Hotkeys().SetPaused(true);

    CustomHotkeyEntry created;
    bool ok = EditHotkeyDialog::ShowModal(
        hwnd_, nullptr,
        [this](const HotkeyBinding& b) { return app_.FindConflictDescription(b, L"", L""); },
        created);

    if (ok) {
        app_.Config().customHotkeys.push_back(std::move(created));
        app_.SaveAndReloadHotkeys();
    }
    app_.Hotkeys().SetPaused(wasPaused);
    RefreshView();
}

void MainWindow::HandleEditCustom(size_t cfgIdx) {
    auto& list = app_.Config().customHotkeys;
    if (cfgIdx >= list.size()) return;

    bool wasPaused = app_.Hotkeys().IsPaused();
    app_.Hotkeys().SetPaused(true);

    std::wstring excludeId = list[cfgIdx].id;
    CustomHotkeyEntry updated;
    bool ok = EditHotkeyDialog::ShowModal(
        hwnd_, &list[cfgIdx],
        [this, &excludeId](const HotkeyBinding& b) { return app_.FindConflictDescription(b, excludeId, L""); },
        updated);

    if (ok && cfgIdx < list.size()) {
        list[cfgIdx] = std::move(updated);
        app_.SaveAndReloadHotkeys();
    }
    app_.Hotkeys().SetPaused(wasPaused);
    RefreshView();
}

void MainWindow::HandleDeleteCustom(size_t cfgIdx) {
    auto& list = app_.Config().customHotkeys;
    if (cfgIdx >= list.size()) return;

    std::wstring msg = AppBranding::IsSimplifiedChinese()
        ? (L"\u786E\u5B9A\u8981\u5220\u9664\u5FEB\u6377\u952E\u300C" + list[cfgIdx].name + L"\u300D\u5417\uFF1F")
        : (L"Delete hotkey \"" + list[cfgIdx].name + L"\"?");
    int res = MessageBoxW(hwnd_, msg.c_str(),
                          AppBranding::T(L"\u786E\u8BA4\u5220\u9664", L"Confirm Delete"),
                          MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
    if (res != IDYES) return;

    list.erase(list.begin() + static_cast<ptrdiff_t>(cfgIdx));
    app_.SaveAndReloadHotkeys();
    RefreshView();
}

void MainWindow::HandleEditBuiltIn(size_t cfgIdx) {
    auto& list = app_.Config().builtInActions;
    if (cfgIdx >= list.size()) return;

    bool wasPaused = app_.Hotkeys().IsPaused();
    app_.Hotkeys().SetPaused(true);

    std::wstring actId = list[cfgIdx].actionId;
    HotkeyBinding defHk = AppConfig::GetDefaultBuiltInHotkey(actId);
    HotkeyBinding result;
    bool ok = RecordHotkeyDialog::ShowModal(
        hwnd_,
        AppConfig::GetBuiltInTitle(actId),
        list[cfgIdx].hotkey,
        defHk,
        true,
        [this, &actId](const HotkeyBinding& b) { return app_.FindConflictDescription(b, L"", actId); },
        result);

    if (ok && cfgIdx < list.size()) {
        list[cfgIdx].hotkey = result;
        app_.SaveAndReloadHotkeys();
    }
    app_.Hotkeys().SetPaused(wasPaused);
    RefreshView();
}

void MainWindow::StartImportYaml() {
    if (importingYaml_) return;
    wchar_t fileBuf[MAX_PATH * 4] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = AppBranding::IsSimplifiedChinese()
        ? L"YAML \u914D\u7F6E\u6587\u4EF6 (*.yaml;*.yml)\0*.yaml;*.yml\0\u6240\u6709\u6587\u4EF6 (*.*)\0*.*\0"
        : L"YAML Config (*.yaml;*.yml)\0*.yaml;*.yml\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = static_cast<DWORD>(std::size(fileBuf));
    ofn.lpstrTitle = AppBranding::T(L"\u4ECE YAML \u5BFC\u5165\u914D\u7F6E", L"Import Config from YAML");
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!LazyGetOpenFileNameW(&ofn)) return;

    importingYaml_ = true;
    ComputeStaticChrome();
    InvalidateRect(hwnd_, nullptr, FALSE);

    ImportBridge* bridge = importBridge_;
    if (!bridge) return;
    bridge->AddRef();
    std::wstring selectedPath(fileBuf);
    AppDiscoveryService::DiscoverAsync([bridge, selectedPath](std::vector<DiscoverableApp> apps) {
        HWND notifyHwnd = nullptr;
        AcquireSRWLockExclusive(&bridge->lock);
        if (!bridge->closed && bridge->hwnd) {
            bridge->filePath = selectedPath;
            bridge->apps = std::move(apps);
            bridge->hasResult = true;
            notifyHwnd = bridge->hwnd;
        }
        ReleaseSRWLockExclusive(&bridge->lock);
        if (notifyHwnd) {
            PostMessageW(notifyHwnd, WM_APP_IMPORT_SCAN_DONE, 0, 0);
        }
        bridge->Release();
    }, false);
}

void MainWindow::HandleExportYaml() {
    wchar_t fileBuf[MAX_PATH * 4] = L"keyvoke-config.yaml";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = AppBranding::IsSimplifiedChinese()
        ? L"YAML \u914D\u7F6E\u6587\u4EF6 (*.yaml;*.yml)\0*.yaml;*.yml\0\u6240\u6709\u6587\u4EF6 (*.*)\0*.*\0"
        : L"YAML Config (*.yaml;*.yml)\0*.yaml;*.yml\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = static_cast<DWORD>(std::size(fileBuf));
    ofn.lpstrDefExt = L"yaml";
    ofn.lpstrTitle = AppBranding::T(L"\u5BFC\u51FA\u914D\u7F6E\u4E3A YAML", L"Export Config to YAML");
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
    if (!LazyGetSaveFileNameW(&ofn)) return;

    std::wstring err;
    if (ConfigService::ExportToYamlFile(app_.Config(), AutoStartService::IsEnabled(), fileBuf, &err)) {
        std::wstring msg = std::wstring(AppBranding::T(L"\u914D\u7F6E\u5DF2\u6210\u529F\u5BFC\u51FA\u81F3\uFF1A\n", L"Config exported to:\n")) + fileBuf;
        MessageBoxW(hwnd_, msg.c_str(), AppBranding::T(L"\u5BFC\u51FA\u6210\u529F", L"Export Succeeded"), MB_OK | MB_ICONINFORMATION);
    } else {
        std::wstring msg = std::wstring(AppBranding::T(L"\u5BFC\u51FA\u5931\u8D25\uFF1A", L"Export failed: ")) + err;
        MessageBoxW(hwnd_, msg.c_str(), AppBranding::T(L"\u5BFC\u51FA\u5931\u8D25", L"Export Failed"), MB_OK | MB_ICONERROR);
    }
}

void MainWindow::OpenConfigFolder() {
    EnsureComInitialized();
    std::wstring cfgPath = ConfigService::ConfigFilePath();
    if (FileExists(cfgPath)) {
        PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(cfgPath.c_str());
        if (pidl) {
            SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
            ILFree(pidl);
            return;
        }
    }
    std::wstring dir = GetDirectoryName(cfgPath);
    if (!dir.empty() && DirectoryExists(dir)) {
        ShellExecuteW(nullptr, L"explore", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

void MainWindow::HandleClick(const HitResult& hit) {
    switch (hit.kind) {
        case HitKind::PausePill:
            app_.TogglePause();
            break;
        case HitKind::AddCustomBtn:
        case HitKind::EmptyAddBtn:
            HandleAddCustom();
            break;
        case HitKind::SortByName:
            ToggleCustomSort(CustomSortModes::Name);
            break;
        case HitKind::SortByHotkey:
            ToggleCustomSort(CustomSortModes::Hotkey);
            break;
        case HitKind::CustomHotkeyPill:
        case HitKind::CustomEdit:
            if (hit.index >= 0 && hit.index < static_cast<int>(customRows_.size())) {
                HandleEditCustom(customRows_[static_cast<size_t>(hit.index)].configIndex);
            }
            break;
        case HitKind::CustomDelete:
            if (hit.index >= 0 && hit.index < static_cast<int>(customRows_.size())) {
                HandleDeleteCustom(customRows_[static_cast<size_t>(hit.index)].configIndex);
            }
            break;
        case HitKind::CustomToggle:
            if (hit.index >= 0 && hit.index < static_cast<int>(customRows_.size())) {
                size_t ci = customRows_[static_cast<size_t>(hit.index)].configIndex;
                if (ci < app_.Config().customHotkeys.size()) {
                    app_.Config().customHotkeys[ci].enabled = !app_.Config().customHotkeys[ci].enabled;
                    app_.SaveAndReloadHotkeys();
                    RefreshView();
                }
            }
            break;
        case HitKind::BuiltInHotkeyPill:
            if (hit.index >= 0 && hit.index < static_cast<int>(builtInRows_.size())) {
                HandleEditBuiltIn(builtInRows_[static_cast<size_t>(hit.index)].configIndex);
            }
            break;
        case HitKind::BuiltInToggle:
            if (hit.index >= 0 && hit.index < static_cast<int>(builtInRows_.size())) {
                size_t ci = builtInRows_[static_cast<size_t>(hit.index)].configIndex;
                if (ci < app_.Config().builtInActions.size()) {
                    app_.Config().builtInActions[ci].enabled = !app_.Config().builtInActions[ci].enabled;
                    app_.SaveAndReloadHotkeys();
                    RefreshView();
                }
            }
            break;
        case HitKind::FooterAutoStart:
            app_.SetAutoStart(!AutoStartService::IsEnabled());
            break;
        case HitKind::FooterStartMin:
            app_.Config().startMinimizedToTray = !app_.Config().startMinimizedToTray;
            ConfigService::Save(app_.Config());
            RefreshView();
            break;
        case HitKind::FooterVolumeOsd:
            app_.Config().showVolumeOsd = !app_.Config().showVolumeOsd;
            ConfigService::Save(app_.Config());
            RefreshView();
            break;
        case HitKind::FooterImportYaml:
            StartImportYaml();
            break;
        case HitKind::FooterExportYaml:
            HandleExportYaml();
            break;
        case HitKind::FooterOpenConfigDir:
            OpenConfigFolder();
            break;
        default:
            break;
    }
}

LRESULT CALLBACK MainWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }

    auto* self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = static_cast<LONG>(720.0f * self->scale_);
            mmi->ptMinTrackSize.y = static_cast<LONG>(500.0f * self->scale_);
            return 0;
        }
        case WM_SIZE:
            self->ComputeStaticChrome();
            self->LayoutBody();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_DPICHANGED: {
            self->dpi_ = HIWORD(wParam);
            self->scale_ = static_cast<float>(self->dpi_) / 96.0f;
            auto* suggested = reinterpret_cast<const RECT*>(lParam);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            self->ComputeStaticChrome();
            self->LayoutBody();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_SETTINGCHANGE: {
            if (lParam && EqualsIgnoreCase(reinterpret_cast<const wchar_t*>(lParam), L"ImmersiveColorSet")) {
                if (ThemeService::Refresh()) {
                    self->app_.OnThemeChanged();
                }
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            self->RenderToCanvas();
            self->canvas_.PresentToDC(hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_APP_ICON_READY:
            if (self->iconLoader_ && self->iconLoader_->DrainCompleted()) {
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_APP_IMPORT_SCAN_DONE: {
            self->importingYaml_ = false;
            bool got = false;
            std::wstring filePath;
            std::vector<DiscoverableApp> apps;
            if (self->importBridge_) {
                AcquireSRWLockExclusive(&self->importBridge_->lock);
                if (self->importBridge_->hasResult) {
                    got = true;
                    filePath = std::move(self->importBridge_->filePath);
                    apps = std::move(self->importBridge_->apps);
                    self->importBridge_->hasResult = false;
                }
                ReleaseSRWLockExclusive(&self->importBridge_->lock);
            }
            if (got) {
                YamlImportSummary summary;
                std::wstring err;
                if (ConfigService::ImportFromYamlFile(filePath, self->app_.Config(), apps, summary, &err)) {
                    if (summary.startWithWindows.has_value()) {
                        self->app_.SetAutoStart(*summary.startWithWindows);
                    }
                    if (self->iconLoader_) self->iconLoader_->Reset();
                    self->app_.SaveAndReloadHotkeys();
                    self->RefreshView();

                    std::wstring msgText;
                    if (AppBranding::IsSimplifiedChinese()) {
                        msgText = L"\u914D\u7F6E\u5BFC\u5165\u5B8C\u6210\uFF1A\n"
                                  L"\u2022 \u5DF2\u66F4\u65B0\u5185\u7F6E\u5FEB\u6377\u952E\uFF1A" + IntToWStr(summary.builtInUpdated) + L" \u9879\n"
                                  L"\u2022 \u5DF2\u5339\u914D\u5E76\u5BFC\u5165\u5E94\u7528/\u6587\u4EF6\uFF1A" + IntToWStr(summary.customMatched) + L" \u9879";
                        if (!summary.importedFiles.empty()) {
                            msgText += L"\n\u2022 \u5DF2\u5BFC\u5165\u672C\u5730\u6587\u4EF6\uFF08\u8BF7\u786E\u8BA4\u8DEF\u5F84\u53EF\u4FE1\uFF09\uFF1A";
                            for (const auto& f : summary.importedFiles) msgText += L"\n  - " + f;
                        }
                        if (!summary.unmatchedApps.empty()) {
                            msgText += L"\n\u2022 \u672C\u673A\u672A\u627E\u5230\u4EE5\u4E0B\u5E94\u7528\uFF08\u5DF2\u8DF3\u8FC7\uFF09\uFF1A";
                            for (const auto& u : summary.unmatchedApps) msgText += L"\n  - " + u;
                        }
                    } else {
                        msgText = L"Import completed:\n"
                                  L"\u2022 Built-in hotkeys updated: " + IntToWStr(summary.builtInUpdated) + L"\n"
                                  L"\u2022 Custom apps/files matched: " + IntToWStr(summary.customMatched);
                        if (!summary.importedFiles.empty()) {
                            msgText += L"\n\u2022 Imported local files (verify trusted paths):";
                            for (const auto& f : summary.importedFiles) msgText += L"\n  - " + f;
                        }
                        if (!summary.unmatchedApps.empty()) {
                            msgText += L"\n\u2022 Not found on this PC (skipped):";
                            for (const auto& u : summary.unmatchedApps) msgText += L"\n  - " + u;
                        }
                    }
                    MessageBoxW(hwnd, msgText.c_str(),
                                AppBranding::T(L"\u5BFC\u5165\u6210\u529F", L"Import Succeeded"),
                                MB_OK | MB_ICONINFORMATION);
                } else {
                    std::wstring msgText = std::wstring(AppBranding::T(L"\u5BFC\u5165\u5931\u8D25\uFF1A", L"Import failed: ")) + err;
                    MessageBoxW(hwnd, msgText.c_str(),
                                AppBranding::T(L"\u5BFC\u5165\u5931\u8D25", L"Import Failed"),
                                MB_OK | MB_ICONERROR);
                }
            }
            self->ComputeStaticChrome();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (self->maxScrollY_ > 0.5f) {
                short delta = GET_WHEEL_DELTA_WPARAM(wParam);
                self->scrollY_ -= (static_cast<float>(delta) / WHEEL_DELTA) * (60.0f * self->scale_);
                self->ClampScroll();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            float mx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float my = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            if (self->draggingThumb_ && self->maxScrollY_ > 0.5f) {
                float trackRange = std::max(1.0f, self->rcScrollTrack_.h - self->rcScrollThumb_.h);
                self->scrollY_ = self->dragStartScrollY_ + (my - self->dragStartMouseY_) / trackRange * self->maxScrollY_;
                self->ClampScroll();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            HitResult hit = self->HitTest(mx, my);
            self->hoverMouseX_ = mx;
            self->hoverMouseY_ = my;
            if (hit != self->hovered_) {
                self->hovered_ = hit;
                self->tooltipVisible_ = false;
                KillTimer(hwnd, kTooltipTimerId);
                if (self->GetTooltipText(hit)) {
                    SetTimer(hwnd, kTooltipTimerId, 450, nullptr);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            SetCursor(LoadCursorW(nullptr, hit.kind != HitKind::None ? IDC_HAND : IDC_ARROW));
            return 0;
        }
        case WM_TIMER:
            if (wParam == kTooltipTimerId) {
                KillTimer(hwnd, kTooltipTimerId);
                if (self->GetTooltipText(self->hovered_)) {
                    self->tooltipVisible_ = true;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            break;
        case WM_LBUTTONDOWN: {
            float mx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float my = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            HitResult hit = self->HitTest(mx, my);
            if (hit.kind == HitKind::ScrollThumb && self->maxScrollY_ > 0.5f) {
                self->draggingThumb_ = true;
                self->dragStartMouseY_ = my;
                self->dragStartScrollY_ = self->scrollY_;
                SetCapture(hwnd);
                return 0;
            }
            if (hit.kind != HitKind::None) {
                self->HandleClick(hit);
            }
            return 0;
        }
        case WM_LBUTTONUP:
            if (self->draggingThumb_) {
                self->draggingThumb_ = false;
                ReleaseCapture();
            }
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE && (GetKeyState(VK_CONTROL) & 0x8000) == 0 &&
                (GetKeyState(VK_MENU) & 0x8000) == 0 && (GetKeyState(VK_SHIFT) & 0x8000) == 0) {
                self->HideWindow();
                return 0;
            }
            if (wParam == 'N' && (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
                self->HandleAddCustom();
                return 0;
            }
            break;
        case WM_CLOSE:
            if (!self->app_.IsExiting()) {
                self->HideWindow();
                return 0;
            }
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace keyvoke
