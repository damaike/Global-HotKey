#include "window_manager.h"
#include "common.h"
#include <cmath>
#include <unordered_map>

namespace keyvoke {

namespace {

struct SavedWindowState {
    RECT originalRect{};
    bool wasMaximized = false;
    bool hasPlacement = false;
    WINDOWPLACEMENT originalPlacement{};
    double appliedFraction = 0.0;
    RECT appliedRect{};
};

std::unordered_map<HWND, SavedWindowState> g_savedStates;

static constexpr const wchar_t* kIgnoredClasses[] = {
    L"Progman",
    L"WorkerW",
    L"Shell_TrayWnd",
    L"Shell_SecondaryTrayWnd",
    L"NotifyIconOverflowWindow",
    L"TopLevelWindowForOverflowXamlIsland",
    L"Windows.UI.Core.CoreWindow",
    L"TaskListThumbnailWnd"
};

bool RectsApproximatelyEqual(const RECT& a, const RECT& b, int tolerance) {
    return std::abs(a.left - b.left) <= tolerance &&
           std::abs(a.top - b.top) <= tolerance &&
           std::abs(a.right - b.right) <= tolerance &&
           std::abs(a.bottom - b.bottom) <= tolerance;
}

int ClampBorder(int v) {
    return std::clamp(v, 0, 32);
}

void PruneClosedWindows() {
    for (auto it = g_savedStates.begin(); it != g_savedStates.end();) {
        if (!IsWindow(it->first)) it = g_savedStates.erase(it);
        else ++it;
    }
}

SavedWindowState CaptureWindowState(HWND hWnd, bool isZoomed, const RECT& currentRect) {
    SavedWindowState st;
    st.wasMaximized = isZoomed;
    st.originalRect = currentRect;
    st.originalPlacement.length = sizeof(WINDOWPLACEMENT);
    if (GetWindowPlacement(hWnd, &st.originalPlacement)) {
        st.hasPlacement = true;
    }
    return st;
}

bool RestoreWindow(HWND hWnd, const SavedWindowState& saved) {
    if (saved.wasMaximized && saved.hasPlacement) {
        WINDOWPLACEMENT wp = saved.originalPlacement;
        wp.length = sizeof(WINDOWPLACEMENT);
        wp.showCmd = SW_MAXIMIZE;
        return SetWindowPlacement(hWnd, &wp) != FALSE;
    }

    int w = saved.originalRect.right - saved.originalRect.left;
    int h = saved.originalRect.bottom - saved.originalRect.top;
    if (w > 0 && h > 0) {
        SetWindowPos(hWnd, nullptr, saved.originalRect.left, saved.originalRect.top, w, h,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (saved.wasMaximized) {
        return ShowWindow(hWnd, SW_MAXIMIZE) != FALSE;
    }
    return true;
}

} // namespace

bool WindowManager::ResizeForegroundWindow(double widthFraction) {
    HWND hWnd = GetForegroundWindow();
    if (!hWnd || !IsWindow(hWnd)) return false;

    wchar_t cls[256] = {};
    GetClassNameW(hWnd, cls, static_cast<int>(std::size(cls)));
    for (const wchar_t* ignored : kIgnoredClasses) {
        if (EqualsIgnoreCase(cls, ignored)) return false;
    }

    LONG_PTR style = GetWindowLongPtrW(hWnd, GWL_STYLE);
    if ((style & WS_THICKFRAME) == 0) return false;

    PruneClosedWindows();

    bool isCurrentlyZoomed = IsZoomed(hWnd) != FALSE;
    RECT currentRect{};
    bool hasCurrentRect = GetWindowRect(hWnd, &currentRect) != FALSE;

    auto it = g_savedStates.find(hWnd);
    bool hasSaved = (it != g_savedStates.end());
    bool stillAtSnapped = hasSaved && !isCurrentlyZoomed && hasCurrentRect &&
                          RectsApproximatelyEqual(currentRect, it->second.appliedRect, 16);

    if (stillAtSnapped && std::abs(it->second.appliedFraction - widthFraction) < 0.005) {
        SavedWindowState saved = it->second;
        g_savedStates.erase(it);
        return RestoreWindow(hWnd, saved);
    }

    SavedWindowState stateToStore = stillAtSnapped
        ? it->second
        : CaptureWindowState(hWnd, isCurrentlyZoomed, currentRect);

    if (IsIconic(hWnd) || isCurrentlyZoomed) {
        ShowWindow(hWnd, SW_RESTORE);
    }

    HMONITOR hMonitor = MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST);
    if (!hMonitor) return false;

    MONITORINFO mi{};
    mi.cbSize = sizeof(MONITORINFO);
    if (!GetMonitorInfoW(hMonitor, &mi)) return false;

    const RECT& work = mi.rcWork;
    int workW = work.right - work.left;
    int workH = work.bottom - work.top;
    int visibleWidth = static_cast<int>(std::lround(workW * widthFraction));
    int visibleHeight = workH;
    int visibleLeft = work.left + (workW - visibleWidth) / 2;
    int visibleTop = work.top;

    int borderLeft = 0, borderTop = 0, borderRight = 0, borderBottom = 0;
    RECT winRect{}, frameRect{};
    if (GetWindowRect(hWnd, &winRect) &&
        SUCCEEDED(LazyDwmGetWindowAttribute(hWnd, 9 /*DWMWA_EXTENDED_FRAME_BOUNDS*/, &frameRect, sizeof(RECT)))) {
        borderLeft = ClampBorder(frameRect.left - winRect.left);
        borderTop = ClampBorder(frameRect.top - winRect.top);
        borderRight = ClampBorder(winRect.right - frameRect.right);
        borderBottom = ClampBorder(winRect.bottom - frameRect.bottom);
    }

    int x = visibleLeft - borderLeft;
    int y = visibleTop - borderTop;
    int w = visibleWidth + borderLeft + borderRight;
    int h = visibleHeight + borderTop + borderBottom;

    BOOL ok = SetWindowPos(hWnd, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    if (ok) {
        RECT appliedRect{};
        if (!GetWindowRect(hWnd, &appliedRect)) {
            appliedRect = { x, y, x + w, y + h };
        }
        stateToStore.appliedFraction = widthFraction;
        stateToStore.appliedRect = appliedRect;
        g_savedStates[hWnd] = stateToStore;
    }
    return ok != FALSE;
}

} // namespace keyvoke
