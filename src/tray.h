#pragma once

#include "common.h"
#include <functional>

namespace keyvoke {

class TrayService {
public:
    struct Callbacks {
        std::function<void()> onOpen;
        std::function<void()> onToggleWindow;
        std::function<void()> onTogglePause;
        std::function<void()> onToggleAutoStart;
        std::function<void()> onExit;
        std::function<void()> onThemeChanged;
    };

    explicit TrayService(Callbacks callbacks);
    ~TrayService();

    TrayService(const TrayService&) = delete;
    TrayService& operator=(const TrayService&) = delete;

    void UpdateState(bool isPaused, bool isAutoStart);
    HWND MessageHwnd() const { return hwnd_; }

    static HICON CreateAppIcon(bool paused);

private:
    static constexpr UINT WM_TRAY_ICON = WM_APP + 10;
    static constexpr UINT kTrayIconId = 1;
    static constexpr UINT kCmdOpen = 1001;
    static constexpr UINT kCmdPause = 1002;
    static constexpr UINT kCmdAutoStart = 1003;
    static constexpr UINT kCmdExit = 1004;

    void AddTrayIcon();
    void ShowContextMenu();
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    Callbacks callbacks_;
    HWND hwnd_ = nullptr;
    HICON activeIcon_ = nullptr;
    HICON pausedIcon_ = nullptr;
    UINT taskbarCreatedMsg_ = 0;
    bool isPaused_ = false;
    bool isAutoStart_ = false;
    bool iconAdded_ = false;
};

} // namespace keyvoke
