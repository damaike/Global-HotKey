#pragma once

#include "models.h"
#include "hotkey_manager.h"
#include "tray.h"
#include "main_window.h"
#include "volume_osd.h"
#include <memory>
#include <string>

namespace keyvoke {

class AppController {
public:
    AppController();
    ~AppController();

    int Run(int argc, wchar_t** argv);

    AppConfig& Config() { return config_; }
    const AppConfig& Config() const { return config_; }
    HotkeyManager& Hotkeys() { return *hotkeyManager_; }
    const HotkeyManager& Hotkeys() const { return *hotkeyManager_; }
    bool IsExiting() const { return isExiting_; }
    bool IsAutoStartEnabled() const { return autoStartEnabled_; }

    void ShowMainWindow();
    void ToggleMainWindow();
    void TogglePause();
    void SetAutoStart(bool enabled);
    void SaveAndReloadHotkeys();
    void OnThemeChanged();
    void ExitApplication();

    std::wstring FindConflictDescription(const HotkeyBinding& candidate,
                                         std::wstring_view excludeCustomId,
                                         std::wstring_view excludeBuiltInId) const;

private:
    void OnHotkeyTriggered(const HotkeyAction& action);
    void ExecuteBuiltInAction(std::wstring_view actionId);
    void ShowVolumeOsd(int percent, bool isMuted);

    HANDLE instanceMutex_ = nullptr;
    HANDLE wakeupEvent_ = nullptr;
    AppConfig config_;
    std::unique_ptr<HotkeyManager> hotkeyManager_;
    std::unique_ptr<TrayService> trayService_;
    std::unique_ptr<MainWindow> mainWindow_;
    std::unique_ptr<VolumeOsdWindow> volumeOsd_;
    bool isExiting_ = false;
    bool autoStartEnabled_ = false;
};

} // namespace keyvoke
