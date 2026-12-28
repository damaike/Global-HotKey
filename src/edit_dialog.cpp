#include "edit_dialog.h"
#include "record_dialog.h"
#include "pinyin_matcher.h"
#include "branding.h"
#include "theme.h"
#include <commdlg.h>
#include <cmath>
#include <mutex>

namespace keyvoke {

// ---------------- AppSearchModel ----------------

void AppSearchModel::SetApps(std::vector<DiscoverableApp> apps) {
    apps_ = std::move(apps);
    rows_.clear();
    rows_.reserve(apps_.size());
    allIndices_.clear();
    allIndices_.reserve(apps_.size());
    recent_.clear();
    recentKeys_.clear();
    currentCategory_.clear();

    for (size_t i = 0; i < apps_.size(); ++i) {
        if (apps_[i].cachedSubtitle.empty()) apps_[i].UpdateSubtitle();
        Row r;
        r.app = &apps_[i];
        r.index = static_cast<int>(i);
        r.initial = apps_[i].name.empty() ? L"?" : std::wstring(1, ToUpperAscii(apps_[i].name[0]));
        rows_.push_back(std::move(r));
        allIndices_.push_back(static_cast<int>(i));
    }
}

const std::vector<int>& AppSearchModel::Search(const std::wstring& category, const std::wstring& rawQuery) {
    if (currentCategory_ != category) {
        recent_.clear();
        recentKeys_.clear();
        currentCategory_ = category;
    }

    std::wstring query = TrimWide(rawQuery);
    if (category.empty() && query.empty()) return allIndices_;

    auto itHit = recent_.find(query);
    if (itHit != recent_.end()) return itHit->second;

    const std::vector<int>* candidates = &allIndices_;
    size_t longest = 0;
    for (const auto& kv : recent_) {
        if (kv.first.size() > longest && StartsWithIgnoreCase(query, kv.first)) {
            candidates = &kv.second;
            longest = kv.first.size();
        }
    }

    SearchQuery sq(query);
    std::vector<int> results;
    results.reserve(candidates->size() < 64 ? candidates->size() : 64);

    bool filterPwa = (category == TargetKinds::EdgePwa);
    for (int idx : *candidates) {
        auto& row = rows_[static_cast<size_t>(idx)];
        const auto& app = *row.app;
        if (!category.empty()) {
            if (filterPwa) {
                if (app.kind != TargetKinds::EdgePwa && app.kind != TargetKinds::ChromePwa) continue;
            } else if (app.kind != category) {
                continue;
            }
        }
        row.score = PinyinMatcher::MatchScore(app.name, app.searchTokens, app.Subtitle(), sq);
        if (row.score > 0) results.push_back(idx);
    }

    if (!query.empty()) {
        std::sort(results.begin(), results.end(), [this](int a, int b) {
            const auto& ra = rows_[static_cast<size_t>(a)];
            const auto& rb = rows_[static_cast<size_t>(b)];
            if (ra.score != rb.score) return ra.score > rb.score;
            return ra.index < rb.index;
        });
    }

    if (recentKeys_.size() >= 8) {
        recent_.erase(recentKeys_.front());
        recentKeys_.pop_front();
    }
    recentKeys_.push_back(query);
    auto [inserted, _] = recent_.emplace(query, std::move(results));
    return inserted->second;
}

// ---------------- EditHotkeyDialog ----------------

namespace {
constexpr const wchar_t* kEditDlgClass = L"KeyVoke_EditHotkeyDialog";
constexpr float kRowDipH = 48.0f;

std::wstring GetEditText(HWND hEdit) {
    if (!hEdit) return {};
    int len = GetWindowTextLengthW(hEdit);
    if (len <= 0) return {};
    std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(hEdit, buf.data(), len + 1);
    buf.resize(static_cast<size_t>(len));
    return buf;
}
} // namespace

std::vector<DiscoverableApp> EditHotkeyDialog::s_cachedApps_;
bool EditHotkeyDialog::s_hasCachedApps_ = false;

void EditHotkeyDialog::ClearCachedApps() {
    s_cachedApps_.clear();
    s_hasCachedApps_ = false;
}

bool EditHotkeyDialog::ShowModal(HWND owner,
                                 const CustomHotkeyEntry* existing,
                                 ConflictChecker conflictChecker,
                                 CustomHotkeyEntry& outEntry) {
    EditHotkeyDialog dlg(owner, existing, std::move(conflictChecker));
    return dlg.RunModal(outEntry);
}

EditHotkeyDialog::EditHotkeyDialog(HWND owner, const CustomHotkeyEntry* existing, ConflictChecker conflictChecker)
    : owner_(owner),
      isEditMode_(existing != nullptr),
      conflictChecker_(std::move(conflictChecker)) {
    if (existing) {
        working_ = *existing;
    } else {
        working_.id = CustomHotkeyEntry::GenerateId();
        working_.kind = TargetKinds::StartMenu;
        working_.enabled = true;
    }
    isAppMode_ = (working_.kind != TargetKinds::File);
}

EditHotkeyDialog::~EditHotkeyDialog() {
    if (scanBridge_) {
        AcquireSRWLockExclusive(&scanBridge_->lock);
        scanBridge_->closed = true;
        scanBridge_->hwnd = nullptr;
        scanBridge_->result.clear();
        ReleaseSRWLockExclusive(&scanBridge_->lock);
        scanBridge_->Release();
        scanBridge_ = nullptr;
    }
    if (iconLoader_) iconLoader_->Close();
    if (hSearchEdit_) RemovePropW(hSearchEdit_, L"KV_DLG");
    if (hFilePathEdit_) RemovePropW(hFilePathEdit_, L"KV_DLG");
    if (hDisplayNameEdit_) RemovePropW(hDisplayNameEdit_, L"KV_DLG");
    if (hEditBgBrush_) DeleteObject(hEditBgBrush_);
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

bool EditHotkeyDialog::RunModal(CustomHotkeyEntry& outEntry) {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = kEditDlgClass;
    RegisterClassExW(&wc);

    dpi_ = owner_ ? ThemeService::GetWindowDpi(owner_) : ThemeService::GetWindowDpi(nullptr);
    scale_ = static_cast<float>(dpi_) / 96.0f;

    int clientW = static_cast<int>(std::lround(560.0f * scale_));
    int clientH = static_cast<int>(std::lround(610.0f * scale_));
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME;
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

    const wchar_t* title = isEditMode_
        ? AppBranding::T(L"\u7F16\u8F91\u5FEB\u6377\u952E", L"Edit Hotkey")
        : AppBranding::T(L"\u6DFB\u52A0\u5E94\u7528\u5FEB\u6377\u952E", L"Add App Hotkey");

    hwnd_ = CreateWindowExW(0, kEditDlgClass, title, style, x, y, winW, winH, owner_, nullptr, hInst, this);
    if (!hwnd_) return false;

    iconLoader_ = std::make_unique<IconLoader>(hwnd_);
    scanBridge_ = new ScanBridge();
    scanBridge_->hwnd = hwnd_;
    ThemeService::ApplyWindowChrome(hwnd_);
    CreateChildControls();
    ComputeLayout();
    PositionChildControls();

    SetWindowTextW(hDisplayNameEdit_, working_.name.c_str());
    if (!isAppMode_) {
        SetWindowTextW(hFilePathEdit_, working_.target.c_str());
    }
    UpdateValidation();

    if (owner_) EnableWindow(owner_, FALSE);
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);

    if (isAppMode_) {
        LoadDiscoveredApps(false);
        SetFocus(hSearchEdit_);
    } else {
        SetFocus(hFilePathEdit_);
    }

    MSG msg{};
    while (!finished_ && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (scanBridge_) {
        AcquireSRWLockExclusive(&scanBridge_->lock);
        scanBridge_->closed = true;
        scanBridge_->hwnd = nullptr;
        scanBridge_->result.clear();
        ReleaseSRWLockExclusive(&scanBridge_->lock);
        scanBridge_->Release();
        scanBridge_ = nullptr;
    }
    if (iconLoader_) iconLoader_->Close();
    if (hSearchEdit_) RemovePropW(hSearchEdit_, L"KV_DLG");
    if (hFilePathEdit_) RemovePropW(hFilePathEdit_, L"KV_DLG");
    if (hDisplayNameEdit_) RemovePropW(hDisplayNameEdit_, L"KV_DLG");

    if (owner_) {
        EnableWindow(owner_, TRUE);
        SetForegroundWindow(owner_);
    }

    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }

    if (accepted_) {
        outEntry = working_;
        return true;
    }
    return false;
}

void EditHotkeyDialog::CloseDialog(bool accepted) {
    if (accepted) {
        working_.name = TrimWide(GetEditText(hDisplayNameEdit_));
        if (!isAppMode_) {
            std::wstring path = TrimWide(GetEditText(hFilePathEdit_));
            working_.kind = TargetKinds::File;
            working_.target = path;
            working_.arguments.clear();
            working_.workingDirectory = FileExists(path) ? GetDirectoryName(path) : L"";
            working_.appUserModelId.clear();
            working_.executablePath = EndsWithIgnoreCase(path, L".exe") ? path : L"";
            working_.iconPath = path;
            working_.iconIndex = 0;
        }
    }
    accepted_ = accepted;
    finished_ = true;
}

void EditHotkeyDialog::CreateChildControls() {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    DWORD editStyle = WS_CHILD | ES_AUTOHSCROLL;

    hSearchEdit_ = CreateWindowExW(0, L"EDIT", L"", editStyle | WS_VISIBLE,
                                   0, 0, 100, 24, hwnd_, reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdSearchEdit)), hInst, nullptr);
    hFilePathEdit_ = CreateWindowExW(0, L"EDIT", L"", editStyle,
                                     0, 0, 100, 24, hwnd_, reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdFilePathEdit)), hInst, nullptr);
    hDisplayNameEdit_ = CreateWindowExW(0, L"EDIT", L"", editStyle | WS_VISIBLE,
                                        0, 0, 100, 24, hwnd_, reinterpret_cast<HMENU>(static_cast<intptr_t>(kIdDisplayNameEdit)), hInst, nullptr);

    SetPropW(hSearchEdit_, L"KV_DLG", this);
    SetPropW(hFilePathEdit_, L"KV_DLG", this);
    SetPropW(hDisplayNameEdit_, L"KV_DLG", this);

    origSearchProc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(hSearchEdit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(EditSubclassProc)));
    origFileProc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(hFilePathEdit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(EditSubclassProc)));
    origNameProc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(hDisplayNameEdit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(EditSubclassProc)));

    UpdateChildFontsAndTheme();
}

void EditHotkeyDialog::UpdateChildFontsAndTheme() {
    HFONT f = fonts_.Get(FontKind::UiRegular, 13.0f, dpi_);
    SendMessageW(hSearchEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
    SendMessageW(hFilePathEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
    SendMessageW(hDisplayNameEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);

    if (hEditBgBrush_) DeleteObject(hEditBgBrush_);
    hEditBgBrush_ = CreateSolidBrush(ThemeService::Palette().surface.ToColorRef());
}

void EditHotkeyDialog::ComputeLayout() {
    if (!hwnd_) return;
    RECT cr{};
    GetClientRect(hwnd_, &cr);
    float w = static_cast<float>(cr.right - cr.left);
    float h = static_cast<float>(cr.bottom - cr.top);
    float s = scale_;
    float m = 20.0f * s;

    // Row 0: Mode selector + Refresh
    float modeH = 34.0f * s;
    float segW1 = 96.0f * s;
    float segW2 = 86.0f * s;
    float pad = 3.0f * s;
    rcModeBox_ = RectF{ m, m, segW1 + segW2 + pad * 2.0f, modeH };
    rcModeApp_ = RectF{ m + pad, m + pad, segW1, modeH - pad * 2.0f };
    rcModeFile_ = RectF{ rcModeApp_.Right(), m + pad, segW2, modeH - pad * 2.0f };

    float refW = 82.0f * s;
    rcRefresh_ = RectF{ w - m - refW, m + 1.0f * s, refW, modeH - 2.0f * s };

    // Bottom buttons
    float btnH = 34.0f * s;
    float btnY = h - m - btnH;
    rcSave_ = RectF{ w - m - 84.0f * s, btnY, 84.0f * s, btnH };
    rcCancel_ = RectF{ rcSave_.x - 8.0f * s - 76.0f * s, btnY, 76.0f * s, btnH };

    // Validation line
    float valH = validationText_.empty() ? 0.0f : 22.0f * s;
    float bottomCardH = 88.0f * s;
    float bottomCardY = btnY - 14.0f * s - valH - bottomCardH;
    rcValidation_ = RectF{ m + 2.0f * s, bottomCardY + bottomCardH + 6.0f * s, w - m * 2.0f, valH };

    rcBottomCard_ = RectF{ m, bottomCardY, w - m * 2.0f, bottomCardH };
    float innerPad = 14.0f * s;
    float hotkeyW = 210.0f * s;
    float gap = 12.0f * s;
    float nameW = rcBottomCard_.w - innerPad * 2.0f - hotkeyW - gap;
    float inputY = rcBottomCard_.y + innerPad + 22.0f * s;
    float inputH = 36.0f * s;
    rcNameBox_ = RectF{ rcBottomCard_.x + innerPad, inputY, std::max(80.0f * s, nameW), inputH };
    rcHotkeyBox_ = RectF{ rcNameBox_.Right() + gap, inputY, hotkeyW, inputH };

    // Middle panel (App Picker or File Picker)
    float midTop = rcModeBox_.Bottom() + 12.0f * s;
    float midBottom = rcBottomCard_.y - 12.0f * s;

    // App Picker
    rcSearchBox_ = RectF{ m, midTop, w - m * 2.0f, 36.0f * s };

    float filterY = rcSearchBox_.Bottom() + 8.0f * s;
    float filterH = 26.0f * s;
    const wchar_t* labels[4] = {
        AppBranding::T(L"\u5168\u90E8", L"All"),
        AppBranding::T(L"\u5E94\u7528", L"Apps"),
        L"Edge / Chrome PWA",
        AppBranding::T(L"\u7CFB\u7EDF\u5E94\u7528", L"System")
    };
    float fx = m;
    if (canvas_.Width() == 0) canvas_.Resize(16, 16);
    HFONT filterFont = fonts_.Get(FontKind::UiSemiBold, 12.0f, dpi_);
    for (int i = 0; i < 4; ++i) {
        SIZE sz = canvas_.MeasureText(labels[i], filterFont);
        float pw = sz.cx + 22.0f * s;
        rcFilters_[i] = RectF{ fx, filterY, pw, filterH };
        fx += pw + 6.0f * s;
    }

    float listTop = filterY + filterH + 8.0f * s;
    rcListCard_ = RectF{ m, listTop, w - m * 2.0f, std::max(80.0f * s, midBottom - listTop) };
    float listPad = 5.0f * s;
    rcListViewport_ = RectF{ rcListCard_.x + listPad, rcListCard_.y + listPad,
                             rcListCard_.w - listPad * 2.0f - 9.0f * s, rcListCard_.h - listPad * 2.0f };
    rcScrollTrack_ = RectF{ rcListCard_.Right() - 10.0f * s, rcListViewport_.y, 7.0f * s, rcListViewport_.h };

    // File Picker
    rcFilePanel_ = RectF{ m, midTop, w - m * 2.0f, 134.0f * s };
    float fpPad = 16.0f * s;
    float browseW = 78.0f * s;
    rcFilePathBox_ = RectF{ rcFilePanel_.x + fpPad, rcFilePanel_.y + fpPad + 24.0f * s,
                            rcFilePanel_.w - fpPad * 2.0f - browseW - 8.0f * s, 36.0f * s };
    rcBrowseBtn_ = RectF{ rcFilePathBox_.Right() + 8.0f * s, rcFilePathBox_.y, browseW, 36.0f * s };

    ClampScroll();
}

void EditHotkeyDialog::PositionChildControls() {
    float s = scale_;
    auto placeEdit = [&](HWND hEdit, const RectF& box, bool visible) {
        if (!hEdit) return;
        int padX = static_cast<int>(std::lround(11.0f * s));
        int editH = static_cast<int>(std::lround(20.0f * s));
        int y = static_cast<int>(std::lround(box.y + (box.h - editH) * 0.5f));
        SetWindowPos(hEdit, nullptr,
                     static_cast<int>(std::lround(box.x)) + padX,
                     y,
                     std::max(10, static_cast<int>(std::lround(box.w)) - padX * 2),
                     editH,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        ShowWindow(hEdit, visible ? SW_SHOW : SW_HIDE);
    };

    placeEdit(hSearchEdit_, rcSearchBox_, isAppMode_);
    placeEdit(hFilePathEdit_, rcFilePathBox_, !isAppMode_);
    placeEdit(hDisplayNameEdit_, rcNameBox_, true);
}

void EditHotkeyDialog::ClampScroll() {
    float contentH = static_cast<float>(filteredRows_.size()) * (kRowDipH * scale_);
    maxScrollY_ = std::max(0.0f, contentH - rcListViewport_.h);
    scrollY_ = std::clamp(scrollY_, 0.0f, maxScrollY_);

    if (maxScrollY_ > 0.5f && contentH > 0.0f) {
        float thumbH = std::max(28.0f * scale_, rcScrollTrack_.h * (rcListViewport_.h / contentH));
        float thumbY = rcScrollTrack_.y + (rcScrollTrack_.h - thumbH) * (scrollY_ / maxScrollY_);
        rcScrollThumb_ = RectF{ rcScrollTrack_.x, thumbY, rcScrollTrack_.w, thumbH };
    } else {
        rcScrollThumb_ = {};
    }
}

void EditHotkeyDialog::LoadDiscoveredApps(bool forceRefresh) {
    if (scanning_ || (!forceRefresh && searchModel_.TotalCount() > 0)) return;
    if (!forceRefresh && s_hasCachedApps_) {
        searchModel_.SetApps(s_cachedApps_);
        ApplyAppFilter();
        return;
    }

    scanning_ = true;
    int ver = ++scanVersion_;
    s_hasCachedApps_ = false;
    s_cachedApps_.clear();
    filteredRows_.clear();
    selectedFilteredIdx_ = -1;
    if (iconLoader_) iconLoader_->Reset();
    InvalidateRect(hwnd_, nullptr, FALSE);

    ScanBridge* bridge = scanBridge_;
    if (!bridge) return;
    bridge->AddRef();
    AppDiscoveryService::DiscoverAsync([bridge, ver](std::vector<DiscoverableApp> apps) {
        HWND notifyHwnd = nullptr;
        AcquireSRWLockExclusive(&bridge->lock);
        if (!bridge->closed && bridge->hwnd) {
            bridge->result = std::move(apps);
            bridge->resultVersion = ver;
            bridge->hasResult = true;
            notifyHwnd = bridge->hwnd;
        }
        ReleaseSRWLockExclusive(&bridge->lock);
        if (notifyHwnd) {
            PostMessageW(notifyHwnd, WM_APP_SCAN_DONE, 0, 0);
        }
        bridge->Release();
    }, true);
}

void EditHotkeyDialog::ApplyAppFilter() {
    if (searchModel_.TotalCount() == 0 && scanning_) return;

    std::wstring query = GetEditText(hSearchEdit_);
    std::wstring category;
    if (filterIdx_ == 1) category = TargetKinds::StartMenu;
    else if (filterIdx_ == 2) category = TargetKinds::EdgePwa;
    else if (filterIdx_ == 3) category = TargetKinds::Uwp;

    filteredRows_ = searchModel_.Search(category, query);
    selectedFilteredIdx_ = -1;
    scrollY_ = 0.0f;

    if (!working_.target.empty()) {
        for (size_t i = 0; i < filteredRows_.size(); ++i) {
            const auto& row = searchModel_.GetRow(filteredRows_[i]);
            if (IsCurrentTargetMatch(*row.app)) {
                suppressNameOverwrite_ = true;
                SelectFilteredIndex(static_cast<int>(i), true);
                suppressNameOverwrite_ = false;
                break;
            }
        }
    }

    ClampScroll();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool EditHotkeyDialog::IsCurrentTargetMatch(const DiscoverableApp& app) const {
    if (working_.target.empty()) return false;
    if (EqualsIgnoreCase(app.target, working_.target) && EqualsIgnoreCase(app.arguments, working_.arguments)) {
        return true;
    }
    return !app.appUserModelId.empty() && EqualsIgnoreCase(app.appUserModelId, working_.appUserModelId);
}

void EditHotkeyDialog::SelectFilteredIndex(int filteredIdx, bool scrollIntoView) {
    if (filteredIdx < 0 || filteredIdx >= static_cast<int>(filteredRows_.size())) return;
    selectedFilteredIdx_ = filteredIdx;

    const auto& app = *searchModel_.GetRow(filteredRows_[static_cast<size_t>(filteredIdx)]).app;
    working_.kind = app.kind;
    working_.target = app.target;
    working_.arguments = app.arguments;
    working_.workingDirectory = app.workingDirectory;
    working_.appUserModelId = app.appUserModelId;
    working_.executablePath = app.executablePath;
    working_.iconPath = app.iconPath;
    working_.iconIndex = app.iconIndex;

    if (!suppressNameOverwrite_) {
        working_.name = app.name;
        SetWindowTextW(hDisplayNameEdit_, app.name.c_str());
    }

    if (scrollIntoView) {
        float rowH = kRowDipH * scale_;
        float top = filteredIdx * rowH;
        float bot = top + rowH;
        if (top < scrollY_) scrollY_ = top;
        else if (bot > scrollY_ + rcListViewport_.h) scrollY_ = bot - rcListViewport_.h;
        ClampScroll();
    }

    UpdateValidation();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void EditHotkeyDialog::OnModeChanged() {
    PositionChildControls();
    if (isAppMode_) {
        LoadDiscoveredApps(false);
        SetFocus(hSearchEdit_);
    } else {
        SetFocus(hFilePathEdit_);
    }
    UpdateValidation();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void EditHotkeyDialog::UpdateValidation() {
    std::wstring warning;
    bool valid = true;

    if (!isAppMode_) {
        std::wstring p = TrimWide(GetEditText(hFilePathEdit_));
        if (p.empty()) valid = false;
    } else {
        if (working_.target.empty()) valid = false;
    }

    working_.name = TrimWide(GetEditText(hDisplayNameEdit_));
    if (working_.name.empty()) valid = false;

    if (!working_.hotkey.IsValid()) {
        valid = false;
    } else if (conflictChecker_) {
        std::wstring conflict = conflictChecker_(working_.hotkey);
        if (!conflict.empty()) {
            warning = std::wstring(AppBranding::T(L"\u4E0E\u73B0\u6709\u5FEB\u6377\u952E\u51B2\u7A81\uFF1A", L"Conflicts with: ")) + conflict;
            valid = false;
        }
    }

    bool warningVisChanged = (warning.empty() != validationText_.empty());
    validationText_ = std::move(warning);
    saveEnabled_ = valid;
    if (warningVisChanged) {
        ComputeLayout();
        PositionChildControls();
    }
}

void EditHotkeyDialog::BrowseFile() {
    wchar_t fileBuf[MAX_PATH * 4] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = AppBranding::IsSimplifiedChinese()
        ? L"\u6240\u6709\u6587\u4EF6 (*.*)\0*.*\0"
        : L"All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = static_cast<DWORD>(std::size(fileBuf));
    ofn.lpstrTitle = AppBranding::T(L"\u9009\u62E9\u8981\u4F7F\u7528\u5FEB\u6377\u952E\u6253\u5F00\u7684\u6587\u4EF6", L"Select Target File");
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    if (LazyGetOpenFileNameW(&ofn)) {
        SetWindowTextW(hFilePathEdit_, fileBuf);
        if (TrimWideView(GetEditText(hDisplayNameEdit_)).empty()) {
            std::wstring name = GetFileNameWithoutExtension(fileBuf);
            SetWindowTextW(hDisplayNameEdit_, name.c_str());
        }
        UpdateValidation();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void EditHotkeyDialog::HandleHotkeyRecorderKeyDown(WPARAM vkParam) {
    uint32_t vk = static_cast<uint32_t>(vkParam);
    if (vk == 0) return;

    uint32_t mods = RecordHotkeyDialog::CaptureCurrentModifiers();

    if (vk == VK_TAB && mods == 0) {
        hotkeyFocused_ = false;
        hotkeyPreviewText_.clear();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (vk == VK_TAB && mods == HotkeyBinding::kModShift) {
        hotkeyFocused_ = false;
        hotkeyPreviewText_.clear();
        HWND target = isAppMode_ ? hSearchEdit_ : hFilePathEdit_;
        SetFocus(target);
        SendMessageW(target, EM_SETSEL, 0, -1);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (vk == VK_RETURN && mods == 0) {
        UpdateValidation();
        if (saveEnabled_) CloseDialog(true);
        return;
    }
    if (vk == VK_ESCAPE && mods == 0) {
        if (working_.hotkey.IsValid()) {
            working_.hotkey = {};
            hotkeyPreviewText_.clear();
            UpdateValidation();
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else {
            CloseDialog(false);
        }
        return;
    }
    if (vk == VK_BACK && mods == 0) {
        working_.hotkey = {};
        hotkeyPreviewText_.clear();
        UpdateValidation();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (HotkeyBinding::IsModifierVirtualKey(vk)) {
        std::wstring prev = HotkeyBinding::FormatModifierPreview(mods);
        if (!prev.empty()) {
            hotkeyPreviewText_ = prev + L" + ...";
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }

    if (mods == 0) {
        validationText_ = AppBranding::T(
            L"\u5FEB\u6377\u952E\u9700\u81F3\u5C11\u5305\u542B\u4E00\u4E2A\u4FEE\u9970\u952E\uFF08Ctrl / Alt / Shift / Win\uFF09",
            L"Hotkey must include at least one modifier (Ctrl / Alt / Shift / Win)");
        ComputeLayout();
        PositionChildControls();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    working_.hotkey = HotkeyBinding(mods, vk);
    hotkeyPreviewText_.clear();
    UpdateValidation();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

EditHotkeyDialog::HitZone EditHotkeyDialog::HitTest(float x, float y, int* outRowIdx) const {
    if (outRowIdx) *outRowIdx = -1;
    if (rcModeApp_.Contains(x, y)) return HitZone::ModeApp;
    if (rcModeFile_.Contains(x, y)) return HitZone::ModeFile;
    if (isAppMode_ && rcRefresh_.Contains(x, y)) return HitZone::Refresh;
    if (rcSave_.Contains(x, y)) return HitZone::Save;
    if (rcCancel_.Contains(x, y)) return HitZone::Cancel;
    if (rcHotkeyBox_.Contains(x, y)) return HitZone::HotkeyBox;

    if (isAppMode_) {
        for (int i = 0; i < 4; ++i) {
            if (rcFilters_[i].Contains(x, y)) {
                return static_cast<HitZone>(static_cast<int>(HitZone::FilterAll) + i);
            }
        }
        if (maxScrollY_ > 0.5f && rcScrollTrack_.Contains(x, y)) return HitZone::ScrollThumb;
        if (rcListViewport_.Contains(x, y)) {
            int idx = static_cast<int>((y - rcListViewport_.y + scrollY_) / (kRowDipH * scale_));
            if (idx >= 0 && idx < static_cast<int>(filteredRows_.size())) {
                if (outRowIdx) *outRowIdx = idx;
                return HitZone::ListRow;
            }
        }
    } else {
        if (rcBrowseBtn_.Contains(x, y)) return HitZone::BrowseFile;
    }
    return HitZone::None;
}

void EditHotkeyDialog::Render() {
    RECT cr{};
    GetClientRect(hwnd_, &cr);
    int w = cr.right - cr.left;
    int h = cr.bottom - cr.top;
    if (!canvas_.Resize(w, h)) return;

    const auto& pal = ThemeService::Palette();
    float s = scale_;
    bool isDark = ThemeService::IsDark();

    canvas_.Clear(pal.windowBg);

    // 1. Segmented Mode Control
    canvas_.FillRoundedRect(rcModeBox_.x, rcModeBox_.y, rcModeBox_.w, rcModeBox_.h, 8.0f * s, pal.subtleSurface);
    canvas_.StrokeRoundedRect(rcModeBox_.x, rcModeBox_.y, rcModeBox_.w, rcModeBox_.h, 8.0f * s, 1.0f * s, pal.border);

    const RectF& activeSeg = isAppMode_ ? rcModeApp_ : rcModeFile_;
    canvas_.FillRoundedRect(activeSeg.x, activeSeg.y, activeSeg.w, activeSeg.h, 6.0f * s, pal.surface);

    canvas_.DrawTextClearType(AppBranding::T(L"\u5E94\u7528 / PWA", L"App / PWA"),
                              fonts_.Get(isAppMode_ ? FontKind::UiSemiBold : FontKind::UiRegular, 12.5f, dpi_),
                              isAppMode_ ? pal.textPrimary : pal.textSecondary,
                              rcModeApp_.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    canvas_.DrawTextClearType(AppBranding::T(L"\u6307\u5B9A\u6587\u4EF6", L"Local File"),
                              fonts_.Get(!isAppMode_ ? FontKind::UiSemiBold : FontKind::UiRegular, 12.5f, dpi_),
                              !isAppMode_ ? pal.textPrimary : pal.textSecondary,
                              rcModeFile_.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    // Refresh button
    if (isAppMode_) {
        bool hov = (hovered_ == HitZone::Refresh && !scanning_);
        canvas_.FillRoundedRect(rcRefresh_.x, rcRefresh_.y, rcRefresh_.w, rcRefresh_.h, 7.0f * s,
                                hov ? pal.surfaceHover : pal.subtleSurface);
        canvas_.StrokeRoundedRect(rcRefresh_.x, rcRefresh_.y, rcRefresh_.w, rcRefresh_.h, 7.0f * s, 1.0f * s,
                                  hov ? pal.borderStrong : pal.border);
        canvas_.DrawTextClearType(AppBranding::T(L"\u5237\u65B0\u5217\u8868", L"Refresh"),
                                  fonts_.Get(FontKind::UiRegular, 12.5f, dpi_),
                                  scanning_ ? pal.textTertiary : pal.textPrimary,
                                  rcRefresh_.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    // 2. App Picker OR File Picker
    if (isAppMode_) {
        // Search box border
        bool searchFocused = (GetFocus() == hSearchEdit_);
        canvas_.FillRoundedRect(rcSearchBox_.x, rcSearchBox_.y, rcSearchBox_.w, rcSearchBox_.h, 8.0f * s, pal.surface);
        canvas_.StrokeRoundedRect(rcSearchBox_.x, rcSearchBox_.y, rcSearchBox_.w, rcSearchBox_.h, 8.0f * s,
                                  searchFocused ? 1.5f * s : 1.0f * s,
                                  searchFocused ? pal.accent : pal.borderStrong);

        // Category filter pills
        const wchar_t* fLabels[4] = {
            AppBranding::T(L"\u5168\u90E8", L"All"),
            AppBranding::T(L"\u5E94\u7528", L"Apps"),
            L"Edge / Chrome PWA",
            AppBranding::T(L"\u7CFB\u7EDF\u5E94\u7528", L"System")
        };
        for (int i = 0; i < 4; ++i) {
            bool active = (filterIdx_ == i);
            canvas_.FillRoundedRect(rcFilters_[i].x, rcFilters_[i].y, rcFilters_[i].w, rcFilters_[i].h, 12.0f * s,
                                    active ? pal.accentSoft : pal.subtleSurface);
            canvas_.DrawTextClearType(fLabels[i],
                                      fonts_.Get(active ? FontKind::UiSemiBold : FontKind::UiRegular, 12.0f, dpi_),
                                      active ? pal.accentText : pal.textSecondary,
                                      rcFilters_[i].ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }

        // Virtualized Results ListBox Card
        canvas_.FillRoundedRect(rcListCard_.x, rcListCard_.y, rcListCard_.w, rcListCard_.h, 10.0f * s, pal.surface);
        canvas_.StrokeRoundedRect(rcListCard_.x, rcListCard_.y, rcListCard_.w, rcListCard_.h, 10.0f * s, 1.0f * s, pal.border);

        if (scanning_ || filteredRows_.empty()) {
            std::wstring msg = scanning_
                ? AppBranding::T(L"\u6B63\u5728\u626B\u63CF\u5F00\u59CB\u83DC\u5355\u4E0E Edge / Chrome PWA...",
                                 L"Scanning Start Menu apps & Edge / Chrome PWAs...")
                : (TrimWideView(GetEditText(hSearchEdit_)).empty()
                    ? AppBranding::T(L"\u672A\u626B\u63CF\u5230\u5E94\u7528", L"No apps found")
                    : AppBranding::T(L"\u6CA1\u6709\u5339\u914D\u7684\u5E94\u7528\uFF0C\u8BD5\u8BD5\u5176\u4ED6\u62FC\u97F3\u9996\u5B57\u6BCD\u6216\u5173\u952E\u8BCD",
                                     L"No matching apps — try another keyword or initials"));
            canvas_.DrawTextClearType(msg, fonts_.Get(FontKind::UiRegular, 12.5f, dpi_), pal.textSecondary,
                                      rcListCard_.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else {
            canvas_.SetClip(static_cast<int>(rcListViewport_.x), static_cast<int>(rcListViewport_.y),
                            static_cast<int>(rcListViewport_.w), static_cast<int>(rcListViewport_.h));

            float rowH = kRowDipH * s;
            int firstVisible = std::max(0, static_cast<int>(scrollY_ / rowH));
            int lastVisible = std::min(static_cast<int>(filteredRows_.size()) - 1,
                                       static_cast<int>((scrollY_ + rcListViewport_.h) / rowH) + 1);
            int iconPx = static_cast<int>(std::lround(24.0f * s));

            for (int i = firstVisible; i <= lastVisible; ++i) {
                const auto& row = searchModel_.GetRow(filteredRows_[static_cast<size_t>(i)]);
                const auto& app = *row.app;
                float ry = rcListViewport_.y + i * rowH - scrollY_;
                RectF rRect{ rcListViewport_.x, ry + 1.0f * s, rcListViewport_.w, rowH - 2.0f * s };

                if (i == selectedFilteredIdx_) {
                    canvas_.FillRoundedRect(rRect.x, rRect.y, rRect.w, rRect.h, 7.0f * s, pal.accentSoft);
                } else if (i == hoveredFilteredIdx_) {
                    canvas_.FillRoundedRect(rRect.x, rRect.y, rRect.w, rRect.h, 7.0f * s, pal.surfaceHover);
                }

                // On-demand icon ONLY for visible rows!
                float iconBoxX = rRect.x + 10.0f * s;
                float iconBoxY = rRect.y + (rRect.h - 26.0f * s) * 0.5f;
                std::wstring iconKey = app.target + L"|" + app.iconPath + L"|" + IntToWStr(app.iconIndex);
                const IconBitmap* bmp = iconLoader_
                    ? iconLoader_->GetOrRequest(iconKey, app.iconPath, app.iconIndex, app.target,
                                                app.appUserModelId, isDark, iconPx)
                    : nullptr;

                if (bmp && bmp->IsValid()) {
                    int dx = static_cast<int>(std::lround(iconBoxX + 1.0f * s));
                    int dy = static_cast<int>(std::lround(iconBoxY + 1.0f * s));
                    canvas_.BlitPremul(*bmp, dx, dy, iconPx, iconPx);
                } else {
                    canvas_.FillRoundedRect(iconBoxX, iconBoxY, 26.0f * s, 26.0f * s, 6.0f * s, pal.subtleSurface);
                    RECT initRc{ static_cast<LONG>(iconBoxX), static_cast<LONG>(iconBoxY),
                                 static_cast<LONG>(iconBoxX + 26.0f * s), static_cast<LONG>(iconBoxY + 26.0f * s) };
                    canvas_.DrawTextClearType(row.initial, fonts_.Get(FontKind::UiSemiBold, 12.0f, dpi_),
                                              pal.accentText, initRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                }

                // Kind badge on right
                const wchar_t* kLabel = app.KindLabel();
                HFONT kFont = fonts_.Get(FontKind::UiRegular, 11.0f, dpi_);
                SIZE kSz = canvas_.MeasureText(kLabel, kFont);
                float badgeW = kSz.cx + 14.0f * s;
                float badgeH = 20.0f * s;
                float badgeX = rRect.Right() - 10.0f * s - badgeW;
                float badgeY = rRect.y + (rRect.h - badgeH) * 0.5f;
                canvas_.FillRoundedRect(badgeX, badgeY, badgeW, badgeH, 5.0f * s, pal.subtleSurface);
                RECT badgeRc{ static_cast<LONG>(badgeX), static_cast<LONG>(badgeY),
                              static_cast<LONG>(badgeX + badgeW), static_cast<LONG>(badgeY + badgeH) };
                canvas_.DrawTextClearType(kLabel, kFont, pal.textSecondary, badgeRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

                // Name + Subtitle
                float textX = iconBoxX + 34.0f * s;
                float textRight = badgeX - 10.0f * s;
                RECT nameRc{ static_cast<LONG>(textX), static_cast<LONG>(rRect.y + 6.0f * s),
                             static_cast<LONG>(textRight), static_cast<LONG>(rRect.y + 25.0f * s) };
                canvas_.DrawTextClearType(app.name, fonts_.Get(FontKind::UiMedium, 13.0f, dpi_), pal.textPrimary,
                                          nameRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

                RECT subRc{ static_cast<LONG>(textX), static_cast<LONG>(rRect.y + 25.0f * s),
                            static_cast<LONG>(textRight), static_cast<LONG>(rRect.Bottom() - 4.0f * s) };
                canvas_.DrawTextClearType(app.Subtitle(), fonts_.Get(FontKind::UiRegular, 11.0f, dpi_), pal.textTertiary,
                                          subRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            }
            canvas_.ResetClip();

            // Slim scrollbar thumb
            if (maxScrollY_ > 0.5f && rcScrollThumb_.h > 0.0f) {
                uint8_t alpha = (hovered_ == HitZone::ScrollThumb || draggingThumb_) ? 240 : 165;
                canvas_.FillRoundedRect(rcScrollThumb_.x + 1.0f * s, rcScrollThumb_.y,
                                        5.0f * s, rcScrollThumb_.h, 2.5f * s, pal.borderStrong.WithAlpha(alpha));
            }
        }
    } else {
        // File Picker Card
        canvas_.FillRoundedRect(rcFilePanel_.x, rcFilePanel_.y, rcFilePanel_.w, rcFilePanel_.h, 10.0f * s, pal.surface);
        canvas_.StrokeRoundedRect(rcFilePanel_.x, rcFilePanel_.y, rcFilePanel_.w, rcFilePanel_.h, 10.0f * s, 1.0f * s, pal.border);

        float fpPad = 16.0f * s;
        RECT lblRc{ static_cast<LONG>(rcFilePanel_.x + fpPad), static_cast<LONG>(rcFilePanel_.y + fpPad),
                    static_cast<LONG>(rcFilePanel_.Right() - fpPad), static_cast<LONG>(rcFilePanel_.y + fpPad + 20.0f * s) };
        canvas_.DrawTextClearType(AppBranding::T(L"\u76EE\u6807\u6587\u4EF6\u8DEF\u5F84", L"Target File Path"),
                                  fonts_.Get(FontKind::UiSemiBold, 12.5f, dpi_), pal.textSecondary,
                                  lblRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        bool fpFocused = (GetFocus() == hFilePathEdit_);
        canvas_.FillRoundedRect(rcFilePathBox_.x, rcFilePathBox_.y, rcFilePathBox_.w, rcFilePathBox_.h, 8.0f * s, pal.surface);
        canvas_.StrokeRoundedRect(rcFilePathBox_.x, rcFilePathBox_.y, rcFilePathBox_.w, rcFilePathBox_.h, 8.0f * s,
                                  fpFocused ? 1.5f * s : 1.0f * s, fpFocused ? pal.accent : pal.borderStrong);

        bool bHov = (hovered_ == HitZone::BrowseFile);
        canvas_.FillRoundedRect(rcBrowseBtn_.x, rcBrowseBtn_.y, rcBrowseBtn_.w, rcBrowseBtn_.h, 7.0f * s,
                                bHov ? pal.surfaceHover : pal.subtleSurface);
        canvas_.StrokeRoundedRect(rcBrowseBtn_.x, rcBrowseBtn_.y, rcBrowseBtn_.w, rcBrowseBtn_.h, 7.0f * s, 1.0f * s,
                                  bHov ? pal.borderStrong : pal.border);
        canvas_.DrawTextClearType(AppBranding::T(L"\u6D4F\u89C8...", L"Browse..."),
                                  fonts_.Get(FontKind::UiRegular, 12.5f, dpi_), pal.textPrimary,
                                  rcBrowseBtn_.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        RECT descRc{ static_cast<LONG>(rcFilePanel_.x + fpPad), static_cast<LONG>(rcFilePathBox_.Bottom() + 12.0f * s),
                     static_cast<LONG>(rcFilePanel_.Right() - fpPad), static_cast<LONG>(rcFilePanel_.Bottom() - 8.0f * s) };
        canvas_.DrawTextClearType(
            AppBranding::T(L"\u652F\u6301\u4EFB\u610F\u672C\u5730\u6587\u4EF6\uFF08\u6587\u6863\u3001\u811A\u672C\u3001\u53EF\u6267\u884C\u7A0B\u5E8F\u3001\u5FEB\u6377\u65B9\u5F0F\u7B49\uFF09\uFF0C\u6309\u5FEB\u6377\u952E\u65F6\u82E5\u6587\u4EF6\u7A97\u53E3\u5DF2\u6253\u5F00\u5C06\u4F18\u5148\u5207\u6362\u81F3\u8BE5\u7A97\u53E3\u3002",
                           L"Supports any local file (documents, scripts, executables, shortcuts). Switches to an already-open window if found."),
            fonts_.Get(FontKind::UiRegular, 11.5f, dpi_), pal.textTertiary,
            descRc, DT_LEFT | DT_TOP | DT_WORDBREAK);
    }

    // 3. Bottom Card: Display Name & Hotkey Recorder
    canvas_.FillRoundedRect(rcBottomCard_.x, rcBottomCard_.y, rcBottomCard_.w, rcBottomCard_.h, 10.0f * s, pal.surface);
    canvas_.StrokeRoundedRect(rcBottomCard_.x, rcBottomCard_.y, rcBottomCard_.w, rcBottomCard_.h, 10.0f * s, 1.0f * s, pal.border);

    RECT nameLblRc{ static_cast<LONG>(rcNameBox_.x), static_cast<LONG>(rcBottomCard_.y + 12.0f * s),
                    static_cast<LONG>(rcNameBox_.Right()), static_cast<LONG>(rcNameBox_.y - 4.0f * s) };
    canvas_.DrawTextClearType(AppBranding::T(L"\u663E\u793A\u540D\u79F0", L"Display Name"),
                              fonts_.Get(FontKind::UiRegular, 12.0f, dpi_), pal.textSecondary,
                              nameLblRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    bool nameFocused = (GetFocus() == hDisplayNameEdit_);
    canvas_.FillRoundedRect(rcNameBox_.x, rcNameBox_.y, rcNameBox_.w, rcNameBox_.h, 8.0f * s, pal.surface);
    canvas_.StrokeRoundedRect(rcNameBox_.x, rcNameBox_.y, rcNameBox_.w, rcNameBox_.h, 8.0f * s,
                              nameFocused ? 1.5f * s : 1.0f * s, nameFocused ? pal.accent : pal.borderStrong);

    RECT hkLblRc{ static_cast<LONG>(rcHotkeyBox_.x), static_cast<LONG>(rcBottomCard_.y + 12.0f * s),
                  static_cast<LONG>(rcHotkeyBox_.Right()), static_cast<LONG>(rcHotkeyBox_.y - 4.0f * s) };
    canvas_.DrawTextClearType(AppBranding::T(L"\u5FEB\u6377\u952E\uFF08\u70B9\u51FB\u540E\u6309\u952E\uFF09", L"Hotkey (click & press)"),
                              fonts_.Get(FontKind::UiRegular, 12.0f, dpi_), pal.textSecondary,
                              hkLblRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    canvas_.FillRoundedRect(rcHotkeyBox_.x, rcHotkeyBox_.y, rcHotkeyBox_.w, rcHotkeyBox_.h, 8.0f * s, pal.keycapBg);
    canvas_.StrokeRoundedRect(rcHotkeyBox_.x, rcHotkeyBox_.y, rcHotkeyBox_.w, rcHotkeyBox_.h, 8.0f * s,
                              hotkeyFocused_ ? 1.5f * s : 1.0f * s,
                              hotkeyFocused_ ? pal.accent : pal.borderStrong);

    std::wstring hkText;
    Color hkColor = pal.textSecondary;
    if (!hotkeyPreviewText_.empty()) {
        hkText = hotkeyPreviewText_;
        hkColor = pal.accentText;
    } else if (working_.hotkey.IsValid()) {
        hkText = working_.hotkey.DisplayText();
        hkColor = pal.textPrimary;
    } else if (hotkeyFocused_) {
        hkText = AppBranding::T(L"\u8BF7\u6309\u4E0B\u7EC4\u5408\u952E...", L"Press shortcut...");
        hkColor = pal.accentText;
    } else {
        hkText = AppBranding::T(L"\u70B9\u51FB\u5F55\u5236\u5FEB\u6377\u952E", L"Click to record");
    }
    canvas_.DrawTextClearType(hkText, fonts_.Get(FontKind::UiSemiBold, 13.0f, dpi_), hkColor,
                              rcHotkeyBox_.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    // 4. Validation message
    if (!validationText_.empty()) {
        canvas_.DrawTextClearType(validationText_, fonts_.Get(FontKind::UiRegular, 12.0f, dpi_), pal.warning,
                                  rcValidation_.ToRect(), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    // 5. Cancel / Save buttons
    bool cHov = (hovered_ == HitZone::Cancel);
    canvas_.FillRoundedRect(rcCancel_.x, rcCancel_.y, rcCancel_.w, rcCancel_.h, 7.0f * s,
                            cHov ? pal.surfaceHover : pal.subtleSurface);
    canvas_.StrokeRoundedRect(rcCancel_.x, rcCancel_.y, rcCancel_.w, rcCancel_.h, 7.0f * s, 1.0f * s,
                              cHov ? pal.borderStrong : pal.border);
    canvas_.DrawTextClearType(AppBranding::T(L"\u53D6\u6D88", L"Cancel"),
                              fonts_.Get(FontKind::UiRegular, 12.5f, dpi_), pal.textPrimary,
                              rcCancel_.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    Color saveBg = (hovered_ == HitZone::Save && saveEnabled_) ? pal.accentHover : pal.accent;
    if (!saveEnabled_) saveBg = saveBg.WithAlpha(128);
    canvas_.FillRoundedRect(rcSave_.x, rcSave_.y, rcSave_.w, rcSave_.h, 8.0f * s, saveBg);
    canvas_.DrawTextClearType(AppBranding::T(L"\u4FDD\u5B58", L"Save"),
                              fonts_.Get(FontKind::UiSemiBold, 13.0f, dpi_),
                              saveEnabled_ ? Color(255, 255, 255) : Color(255, 255, 255, 180),
                              rcSave_.ToRect(), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

LRESULT CALLBACK EditHotkeyDialog::EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<EditHotkeyDialog*>(GetPropW(hwnd, L"KV_DLG"));
    WNDPROC orig = nullptr;
    if (self) {
        if (hwnd == self->hSearchEdit_) orig = self->origSearchProc_;
        else if (hwnd == self->hFilePathEdit_) orig = self->origFileProc_;
        else if (hwnd == self->hDisplayNameEdit_) orig = self->origNameProc_;
    }

    if (self) {
        if (msg == WM_SETFOCUS) {
            self->hotkeyFocused_ = false;
            self->hotkeyPreviewText_.clear();
            InvalidateRect(self->hwnd_, nullptr, FALSE);
        } else if (msg == WM_KILLFOCUS) {
            InvalidateRect(self->hwnd_, nullptr, FALSE);
        } else if (msg == WM_PAINT && hwnd == self->hSearchEdit_) {
            LRESULT res = CallWindowProcW(orig, hwnd, msg, wParam, lParam);
            if (GetWindowTextLengthW(hwnd) == 0) {
                HDC dc = GetDC(hwnd);
                if (dc) {
                    RECT rc{};
                    GetClientRect(hwnd, &rc);
                    SetBkMode(dc, TRANSPARENT);
                    SetTextColor(dc, ThemeService::Palette().textTertiary.ToColorRef());
                    HGDIOBJ old = SelectObject(dc, self->fonts_.Get(FontKind::UiRegular, 12.5f, self->dpi_));
                    const wchar_t* ph = AppBranding::T(
                        L"\u641C\u7D22\u5E94\u7528\u6216 PWA\uFF08\u652F\u6301\u62FC\u97F3\u9996\u5B57\u6BCD/\u591A\u97F3\u5B57\uFF0C\u5982 TDX\u3001CJ\u3001ZJ\uFF09",
                        L"Search apps or PWAs...");
                    DrawTextW(dc, ph, -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                    SelectObject(dc, old);
                    ReleaseDC(hwnd, dc);
                }
            }
            return res;
        } else if (msg == WM_KEYDOWN) {
            if (hwnd == self->hSearchEdit_) {
                if (wParam == VK_ESCAPE) {
                    if (GetWindowTextLengthW(hwnd) > 0) SetWindowTextW(hwnd, L"");
                    else self->CloseDialog(false);
                    return 0;
                }
                if (wParam == VK_DOWN && !self->filteredRows_.empty()) {
                    int next = (self->selectedFilteredIdx_ < 0) ? 0 : std::min(self->selectedFilteredIdx_ + 1, static_cast<int>(self->filteredRows_.size()) - 1);
                    self->SelectFilteredIndex(next, true);
                    return 0;
                }
                if (wParam == VK_UP && !self->filteredRows_.empty()) {
                    int prev = (self->selectedFilteredIdx_ <= 0) ? 0 : (self->selectedFilteredIdx_ - 1);
                    self->SelectFilteredIndex(prev, true);
                    return 0;
                }
                if (wParam == VK_RETURN && !self->filteredRows_.empty()) {
                    if (self->selectedFilteredIdx_ < 0) self->SelectFilteredIndex(0, true);
                    self->hotkeyFocused_ = true;
                    SetFocus(self->hwnd_);
                    InvalidateRect(self->hwnd_, nullptr, FALSE);
                    return 0;
                }
            } else {
                if (wParam == VK_ESCAPE) {
                    self->CloseDialog(false);
                    return 0;
                }
                if (wParam == VK_RETURN) {
                    self->hotkeyFocused_ = true;
                    SetFocus(self->hwnd_);
                    InvalidateRect(self->hwnd_, nullptr, FALSE);
                    return 0;
                }
            }
        }
    }
    return orig ? CallWindowProcW(orig, hwnd, msg, wParam, lParam) : DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK EditHotkeyDialog::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }

    auto* self = reinterpret_cast<EditHotkeyDialog*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = static_cast<LONG>(500.0f * self->scale_);
            mmi->ptMinTrackSize.y = static_cast<LONG>(520.0f * self->scale_);
            return 0;
        }
        case WM_SIZE:
            self->ComputeLayout();
            self->PositionChildControls();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_DPICHANGED: {
            self->dpi_ = HIWORD(wParam);
            self->scale_ = static_cast<float>(self->dpi_) / 96.0f;
            auto* suggested = reinterpret_cast<const RECT*>(lParam);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            self->UpdateChildFontsAndTheme();
            self->ComputeLayout();
            self->PositionChildControls();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            const auto& pal = ThemeService::Palette();
            SetTextColor(hdc, pal.textPrimary.ToColorRef());
            SetBkColor(hdc, pal.surface.ToColorRef());
            return reinterpret_cast<LRESULT>(self->hEditBgBrush_);
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (code == EN_CHANGE) {
                if (id == kIdSearchEdit) {
                    self->ApplyAppFilter();
                    InvalidateRect(self->hSearchEdit_, nullptr, TRUE);
                } else if (id == kIdFilePathEdit && !self->isAppMode_) {
                    std::wstring p = TrimWide(GetEditText(self->hFilePathEdit_));
                    self->working_.kind = TargetKinds::File;
                    self->working_.target = p;
                    self->working_.arguments.clear();
                    self->working_.workingDirectory = FileExists(p) ? GetDirectoryName(p) : L"";
                    self->working_.appUserModelId.clear();
                    self->working_.executablePath = EndsWithIgnoreCase(p, L".exe") ? p : L"";
                    self->working_.iconPath = p;
                    self->working_.iconIndex = 0;
                    self->UpdateValidation();
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (id == kIdDisplayNameEdit) {
                    self->UpdateValidation();
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        }
        case WM_APP_SCAN_DONE: {
            if (self->scanBridge_) {
                bool got = false;
                int ver = 0;
                std::vector<DiscoverableApp> apps;
                AcquireSRWLockExclusive(&self->scanBridge_->lock);
                if (self->scanBridge_->hasResult) {
                    got = true;
                    ver = self->scanBridge_->resultVersion;
                    apps = std::move(self->scanBridge_->result);
                    self->scanBridge_->hasResult = false;
                }
                ReleaseSRWLockExclusive(&self->scanBridge_->lock);
                if (got && ver == self->scanVersion_) {
                    s_cachedApps_ = apps;
                    s_hasCachedApps_ = true;
                    self->scanning_ = false;
                    self->searchModel_.SetApps(std::move(apps));
                    self->ApplyAppFilter();
                }
            }
            return 0;
        }
        case WM_APP_ICON_READY:
            if (self->iconLoader_ && self->iconLoader_->DrainCompleted()) {
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            self->Render();
            self->canvas_.PresentToDC(hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (self->isAppMode_ && self->maxScrollY_ > 0.5f) {
                short delta = GET_WHEEL_DELTA_WPARAM(wParam);
                self->scrollY_ -= (static_cast<float>(delta) / WHEEL_DELTA) * (kRowDipH * self->scale_ * 2.5f);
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
            int rowIdx = -1;
            HitZone hz = self->HitTest(mx, my, &rowIdx);
            if (hz != self->hovered_ || rowIdx != self->hoveredFilteredIdx_) {
                self->hovered_ = hz;
                self->hoveredFilteredIdx_ = rowIdx;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            SetCursor(LoadCursorW(nullptr, hz != HitZone::None ? IDC_HAND : IDC_ARROW));
            return 0;
        }
        case WM_LBUTTONDOWN: {
            float mx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float my = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            int rowIdx = -1;
            HitZone hz = self->HitTest(mx, my, &rowIdx);
            if (hz == HitZone::ScrollThumb && self->maxScrollY_ > 0.5f) {
                self->draggingThumb_ = true;
                self->dragStartMouseY_ = my;
                self->dragStartScrollY_ = self->scrollY_;
                SetCapture(hwnd);
                return 0;
            }
            if (hz == HitZone::HotkeyBox) {
                self->hotkeyFocused_ = true;
                SetFocus(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            self->hotkeyFocused_ = false;
            self->hotkeyPreviewText_.clear();
            if (hz == HitZone::ListRow && rowIdx >= 0) {
                self->SelectFilteredIndex(rowIdx, false);
                SetFocus(hwnd);
            } else if (hz == HitZone::ModeApp && !self->isAppMode_) {
                self->isAppMode_ = true;
                self->OnModeChanged();
            } else if (hz == HitZone::ModeFile && self->isAppMode_) {
                self->isAppMode_ = false;
                self->OnModeChanged();
            } else if (hz == HitZone::Refresh) {
                self->LoadDiscoveredApps(true);
            } else if (hz >= HitZone::FilterAll && hz <= HitZone::FilterUwp) {
                int newIdx = static_cast<int>(hz) - static_cast<int>(HitZone::FilterAll);
                if (newIdx != self->filterIdx_) {
                    self->filterIdx_ = newIdx;
                    self->ApplyAppFilter();
                }
            } else if (hz == HitZone::BrowseFile) {
                self->BrowseFile();
            } else if (hz == HitZone::Cancel) {
                self->CloseDialog(false);
            } else if (hz == HitZone::Save && self->saveEnabled_) {
                self->CloseDialog(true);
            }
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            float mx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float my = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            int rowIdx = -1;
            if (self->HitTest(mx, my, &rowIdx) == HitZone::ListRow && rowIdx >= 0) {
                self->SelectFilteredIndex(rowIdx, false);
                self->hotkeyFocused_ = true;
                SetFocus(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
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
        case WM_SYSKEYDOWN:
            if (self->hotkeyFocused_) {
                self->HandleHotkeyRecorderKeyDown(wParam);
                return 0;
            }
            if (wParam == VK_ESCAPE) {
                self->CloseDialog(false);
                return 0;
            }
            if (wParam == VK_RETURN && self->isAppMode_ && self->selectedFilteredIdx_ >= 0) {
                self->hotkeyFocused_ = true;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            break;
        case WM_CLOSE:
            self->CloseDialog(false);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace keyvoke
