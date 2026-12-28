#pragma once

#include "models.h"
#include "canvas.h"
#include "icon_loader.h"
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace keyvoke {

class AppController;

class MainWindow {
public:
    explicit MainWindow(AppController& app);
    ~MainWindow();

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    bool EnsureCreated(bool transparentProbe = false);
    void ShowAndActivate();
    void HideWindow();
    void CloseForExit();
    bool IsVisible() const;
    bool IsMinimized() const;
    HWND Hwnd() const { return hwnd_; }

    void InvalidateRows();
    void RefreshView();
    void LayoutBody(); // Computes layout rects for all rows (also used by benchmarks)
    void RenderToCanvas();
    void OnThemeChanged();

    // Used by benchmarks / unit tests
    int CustomRowCount() const { return static_cast<int>(customRows_.size()); }
    bool CustomRowEnabled(int index) const {
        return (index >= 0 && index < static_cast<int>(customRows_.size())) ? customRows_[static_cast<size_t>(index)].enabled : false;
    }
    IconLoader* GetIconLoader() { return iconLoader_.get(); }

private:
    enum class HitKind {
        None,
        PausePill,
        AddCustomBtn,
        SortByName,
        SortByHotkey,
        EmptyAddBtn,
        CustomHotkeyPill,
        CustomToggle,
        CustomEdit,
        CustomDelete,
        BuiltInHotkeyPill,
        BuiltInToggle,
        FooterAutoStart,
        FooterStartMin,
        FooterVolumeOsd,
        FooterImportYaml,
        FooterExportYaml,
        FooterOpenConfigDir,
        ScrollThumb
    };

    struct HitResult {
        HitKind kind = HitKind::None;
        int index = -1;
        bool operator==(const HitResult& o) const { return kind == o.kind && index == o.index; }
        bool operator!=(const HitResult& o) const { return !(*this == o); }
    };

    struct CustomRowVM {
        size_t configIndex = 0;
        std::wstring id;
        std::wstring name;
        std::wstring kindLabel;
        std::wstring subtitle;
        std::wstring hotkeyDisplay;
        std::wstring initial;
        std::wstring errorMessage;
        std::wstring iconKey;
        std::wstring iconPath;
        int iconIndex = 0;
        std::wstring target;
        std::wstring aumid;
        bool enabled = true;

        // Computed layout rects (body content coordinates, before scrollY)
        RectF rowRect{};
        RectF hotkeyRect{};
        RectF toggleRect{};
        RectF editRect{};
        RectF deleteRect{};
    };

    struct BuiltInRowVM {
        size_t configIndex = 0;
        std::wstring actionId;
        std::wstring title;
        std::wstring description;
        std::wstring hotkeyDisplay;
        std::wstring errorMessage;
        const wchar_t* iconGlyph = L"";
        const wchar_t* fracNum = nullptr;
        const wchar_t* fracDen = nullptr;
        bool enabled = true;

        RectF rowRect{};
        RectF hotkeyRect{};
        RectF toggleRect{};
    };

    static constexpr UINT WM_APP_IMPORT_SCAN_DONE = WM_APP + 72;
    static constexpr UINT_PTR kTooltipTimerId = 101;

    const wchar_t* GetTooltipText(const HitResult& hit) const;

    void ComputeStaticChrome();
    void ClampScroll();
    HitResult HitTest(float mx, float my) const;
    void HandleClick(const HitResult& hit);
    void StartImportYaml();
    void HandleExportYaml();
    void OpenConfigFolder();
    void ToggleCustomSort(const wchar_t* mode);
    void HandleAddCustom();
    void HandleEditCustom(size_t cfgIdx);
    void HandleDeleteCustom(size_t cfgIdx);
    void HandleEditBuiltIn(size_t cfgIdx);

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    AppController& app_;
    HWND hwnd_ = nullptr;
    Canvas canvas_;
    FontCache fonts_;
    std::unique_ptr<IconLoader> iconLoader_;
    struct ImportBridge {
        volatile LONG refCount = 1;
        SRWLOCK lock = SRWLOCK_INIT;
        HWND hwnd = nullptr;
        bool closed = false;
        bool hasResult = false;
        std::wstring filePath;
        std::vector<DiscoverableApp> apps;

        void AddRef() { InterlockedIncrement(&refCount); }
        void Release() { if (InterlockedDecrement(&refCount) == 0) delete this; }
    };
    ImportBridge* importBridge_ = nullptr;
    UINT dpi_ = 96;
    float scale_ = 1.0f;
    std::unordered_map<std::wstring, LONG> pillWidthCache_;
    float lastChromeW_ = 0.0f;
    float lastChromeH_ = 0.0f;
    UINT lastChromeDpi_ = 0;
    bool lastChromePaused_ = false;
    bool lastChromeImporting_ = false;
    bool chromeValid_ = false;

    bool rowsDirty_ = true;
    bool hadRegistrationErrors_ = false;
    bool cachedPaused_ = false;
    bool cachedAutoStart_ = false;
    bool cachedStartMin_ = false;
    bool cachedVolumeOsd_ = true;
    bool importingYaml_ = false;
    std::wstring pendingImportFile_;

    std::vector<CustomRowVM> customRows_;
    std::vector<BuiltInRowVM> builtInRows_;

    float scrollY_ = 0.0f;
    float contentHeight_ = 0.0f;
    float maxScrollY_ = 0.0f;
    bool draggingThumb_ = false;
    float dragStartMouseY_ = 0.0f;
    float dragStartScrollY_ = 0.0f;
    HitResult hovered_{};
    bool tooltipVisible_ = false;
    float hoverMouseX_ = 0.0f;
    float hoverMouseY_ = 0.0f;

    // Static chrome rects (window client coordinates)
    RectF rcHeader_{};
    RectF rcPausePill_{};
    RectF rcAddBtn_{};
    RectF rcBody_{};
    RectF rcScrollTrack_{};
    RectF rcScrollThumb_{};
    RectF rcFooter_{};
    RectF rcAutoStart_{};
    RectF rcStartMin_{};
    RectF rcVolumeOsd_{};
    RectF rcImportBtn_{};
    RectF rcExportBtn_{};
    RectF rcConfigDirBtn_{};

    // Body content rects (before scrollY subtraction)
    RectF rcCustomHeader_{};
    RectF rcSortName_{};
    RectF rcSortHotkey_{};
    RectF rcEmptyCard_{};
    RectF rcEmptyAddBtn_{};
    RectF rcCustomCard_{};
    RectF rcBuiltInHeader_{};
    RectF rcBuiltInCard_{};
};

} // namespace keyvoke
