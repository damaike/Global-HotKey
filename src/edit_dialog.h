#pragma once

#include "models.h"
#include "canvas.h"
#include "icon_loader.h"
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace keyvoke {

// Standalone prefix-cached Pinyin app search engine (used by EditHotkeyDialog & benchmarks!)
class AppSearchModel {
public:
    struct Row {
        const DiscoverableApp* app = nullptr;
        int index = 0;
        int score = 0;
        std::wstring initial;
    };

    void SetApps(std::vector<DiscoverableApp> apps);
    const std::vector<DiscoverableApp>& Apps() const { return apps_; }
    const std::vector<int>& Search(const std::wstring& category, const std::wstring& rawQuery);

    const Row& GetRow(int rowIdx) const { return rows_[static_cast<size_t>(rowIdx)]; }
    int TotalCount() const { return static_cast<int>(rows_.size()); }

private:
    std::vector<DiscoverableApp> apps_;
    std::vector<Row> rows_;
    std::vector<int> allIndices_;
    std::wstring currentCategory_;
    std::unordered_map<std::wstring, std::vector<int>, CaseInsensitiveHash, CaseInsensitiveEqual> recent_;
    std::deque<std::wstring> recentKeys_;
};

class EditHotkeyDialog {
public:
    using ConflictChecker = std::function<std::wstring(const HotkeyBinding&)>;

    static bool ShowModal(HWND owner,
                          const CustomHotkeyEntry* existing,
                          ConflictChecker conflictChecker,
                          CustomHotkeyEntry& outEntry);

    static void ClearCachedApps();

private:
    enum class HitZone {
        None,
        ModeApp,
        ModeFile,
        Refresh,
        FilterAll,
        FilterApps,
        FilterPwa,
        FilterUwp,
        BrowseFile,
        HotkeyBox,
        Cancel,
        Save,
        ListRow,
        ScrollThumb
    };

    static constexpr UINT WM_APP_SCAN_DONE = WM_APP + 61;
    static constexpr int kIdSearchEdit = 201;
    static constexpr int kIdFilePathEdit = 202;
    static constexpr int kIdDisplayNameEdit = 203;

    EditHotkeyDialog(HWND owner, const CustomHotkeyEntry* existing, ConflictChecker conflictChecker);
    ~EditHotkeyDialog();

    bool RunModal(CustomHotkeyEntry& outEntry);
    void CreateChildControls();
    void UpdateChildFontsAndTheme();
    void ComputeLayout();
    void PositionChildControls();
    void LoadDiscoveredApps(bool forceRefresh);
    void ApplyAppFilter();
    void SelectFilteredIndex(int filteredIdx, bool scrollIntoView);
    void OnModeChanged();
    void UpdateValidation();
    void Render();
    HitZone HitTest(float x, float y, int* outRowIdx = nullptr) const;
    void HandleHotkeyRecorderKeyDown(WPARAM vk);
    void BrowseFile();
    void ClampScroll();
    void CloseDialog(bool accepted);
    bool IsCurrentTargetMatch(const DiscoverableApp& app) const;

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HWND owner_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND hSearchEdit_ = nullptr;
    HWND hFilePathEdit_ = nullptr;
    HWND hDisplayNameEdit_ = nullptr;
    WNDPROC origSearchProc_ = nullptr;
    WNDPROC origFileProc_ = nullptr;
    WNDPROC origNameProc_ = nullptr;
    HBRUSH hEditBgBrush_ = nullptr;

    Canvas canvas_;
    FontCache fonts_;
    std::unique_ptr<IconLoader> iconLoader_;
    struct ScanBridge {
        volatile LONG refCount = 1;
        SRWLOCK lock = SRWLOCK_INIT;
        HWND hwnd = nullptr;
        bool closed = false;
        bool hasResult = false;
        int resultVersion = 0;
        std::vector<DiscoverableApp> result;

        void AddRef() { InterlockedIncrement(&refCount); }
        void Release() { if (InterlockedDecrement(&refCount) == 0) delete this; }
    };
    ScanBridge* scanBridge_ = nullptr;
    UINT dpi_ = 96;
    float scale_ = 1.0f;

    bool isEditMode_ = false;
    bool isAppMode_ = true;
    int filterIdx_ = 0; // 0=All, 1=StartMenu, 2=PWA, 3=UWP
    bool scanning_ = false;
    int scanVersion_ = 0;
    bool suppressNameOverwrite_ = false;

    CustomHotkeyEntry working_;
    ConflictChecker conflictChecker_;
    AppSearchModel searchModel_;
    std::vector<int> filteredRows_;
    int selectedFilteredIdx_ = -1;
    int hoveredFilteredIdx_ = -1;
    float scrollY_ = 0.0f;
    float maxScrollY_ = 0.0f;
    bool draggingThumb_ = false;
    float dragStartMouseY_ = 0.0f;
    float dragStartScrollY_ = 0.0f;

    bool hotkeyFocused_ = false;
    std::wstring hotkeyPreviewText_;
    std::wstring validationText_;
    bool saveEnabled_ = false;
    HitZone hovered_ = HitZone::None;
    bool accepted_ = false;
    bool finished_ = false;

    // Layout rects (physical pixels)
    RectF rcModeBox_{};
    RectF rcModeApp_{};
    RectF rcModeFile_{};
    RectF rcRefresh_{};
    RectF rcSearchBox_{};
    RectF rcFilters_[4]{};
    RectF rcListCard_{};
    RectF rcListViewport_{};
    RectF rcScrollTrack_{};
    RectF rcScrollThumb_{};
    RectF rcFilePanel_{};
    RectF rcFilePathBox_{};
    RectF rcBrowseBtn_{};
    RectF rcBottomCard_{};
    RectF rcNameBox_{};
    RectF rcHotkeyBox_{};
    RectF rcValidation_{};
    RectF rcCancel_{};
    RectF rcSave_{};

    static std::vector<DiscoverableApp> s_cachedApps_;
    static bool s_hasCachedApps_;
};

} // namespace keyvoke
