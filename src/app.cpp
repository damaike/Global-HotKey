#include "app.h"
#include "autostart.h"
#include "app_launcher.h"
#include "branding.h"
#include "config.h"
#include "core_audio.h"
#include "theme.h"
#include "window_manager.h"

namespace keyvoke {

namespace {

constexpr const wchar_t* kMutexName = L"Local\\KeyVoke_SingleInstance_7E2B8D3C";
constexpr const wchar_t* kWakeupEventName = L"Local\\KeyVoke_Wakeup_7E2B8D3C";

} // namespace

AppController::AppController() = default;

AppController::~AppController() {
    if (volumeOsd_) volumeOsd_.reset();
    if (mainWindow_) mainWindow_.reset();
    if (hotkeyManager_) hotkeyManager_.reset();
    if (trayService_) trayService_.reset();
    if (wakeupEvent_) { CloseHandle(wakeupEvent_); wakeupEvent_ = nullptr; }
    if (instanceMutex_) {
        ReleaseMutex(instanceMutex_);
        CloseHandle(instanceMutex_);
        instanceMutex_ = nullptr;
    }
}

int AppController::Run(int argc, wchar_t** argv) {
    // Per-Monitor V2 DPI awareness (fallback in case manifest is overridden)
    using SetDpiCtxFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    if (auto fn = reinterpret_cast<SetDpiCtxFn>(
            GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext"))) {
        fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    }

    instanceMutex_ = CreateMutexW(nullptr, TRUE, kMutexName);
    if (!instanceMutex_ || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (instanceMutex_) { CloseHandle(instanceMutex_); instanceMutex_ = nullptr; }
        HANDLE hEv = OpenEventW(EVENT_MODIFY_STATE, FALSE, kWakeupEventName);
        if (hEv) {
            SetEvent(hEv);
            CloseHandle(hEv);
        }
        return 0;
    }

    wakeupEvent_ = CreateEventW(nullptr, FALSE, FALSE, kWakeupEventName);

    bool forceShow = false;
    bool forceTray = false;
    for (int i = 1; i < argc; ++i) {
        std::wstring_view arg(argv[i]);
        if (StartsWithIgnoreCase(arg, L"--lang=")) {
            AppBranding::SetLanguageOverride(arg.substr(7));
        } else if (EqualsIgnoreCase(arg, L"--show")) {
            forceShow = true;
        } else if (EqualsIgnoreCase(arg, L"--tray")) {
            forceTray = true;
        }
    }

    AutoStartService::SyncIfMoved();
    config_ = ConfigService::Load();

    hotkeyManager_ = std::make_unique<HotkeyManager>();
    hotkeyManager_->SetCallback([this](const HotkeyAction& a) { OnHotkeyTriggered(a); });
    hotkeyManager_->ApplyConfig(config_);

    TrayService::Callbacks trayCb;
    trayCb.onOpen = [this]() { ShowMainWindow(); };
    trayCb.onToggleWindow = [this]() { ToggleMainWindow(); };
    trayCb.onTogglePause = [this]() { TogglePause(); };
    trayCb.onToggleAutoStart = [this]() { SetAutoStart(!AutoStartService::IsEnabled()); };
    trayCb.onExit = [this]() { ExitApplication(); };
    trayCb.onThemeChanged = [this]() { OnThemeChanged(); };

    trayService_ = std::make_unique<TrayService>(std::move(trayCb));
    autoStartEnabled_ = AutoStartService::IsEnabled();
    trayService_->UpdateState(hotkeyManager_->IsPaused(), autoStartEnabled_);

    if (forceShow || (!forceTray && !config_.startMinimizedToTray)) {
        ShowMainWindow();
    }

    // Zero-extra-thread message loop using MsgWaitForMultipleObjects for wakeup event!
    while (!isExiting_) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                isExiting_ = true;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (isExiting_) break;

        if (wakeupEvent_) {
            DWORD waitRes = MsgWaitForMultipleObjects(1, &wakeupEvent_, FALSE, INFINITE, QS_ALLINPUT);
            if (waitRes == WAIT_OBJECT_0 && !isExiting_) {
                ShowMainWindow();
            }
        } else {
            WaitMessage();
        }
    }

    return 0;
}

void AppController::ShowMainWindow() {
    if (!mainWindow_) {
        mainWindow_ = std::make_unique<MainWindow>(*this);
    }
    mainWindow_->ShowAndActivate();
}

void AppController::ToggleMainWindow() {
    if (mainWindow_ && mainWindow_->IsVisible() && !mainWindow_->IsMinimized()) {
        mainWindow_->HideWindow();
    } else {
        ShowMainWindow();
    }
}

void AppController::TogglePause() {
    hotkeyManager_->SetPaused(!hotkeyManager_->IsPaused());
    if (trayService_) {
        trayService_->UpdateState(hotkeyManager_->IsPaused(), autoStartEnabled_);
    }
    if (mainWindow_ && mainWindow_->IsVisible()) {
        mainWindow_->RefreshView();
    }
}

void AppController::SetAutoStart(bool enabled) {
    AutoStartService::SetEnabled(enabled);
    autoStartEnabled_ = AutoStartService::IsEnabled();
    if (trayService_) {
        trayService_->UpdateState(hotkeyManager_->IsPaused(), autoStartEnabled_);
    }
    if (mainWindow_ && mainWindow_->IsVisible()) {
        mainWindow_->RefreshView();
    }
}

void AppController::SaveAndReloadHotkeys() {
    if (mainWindow_) mainWindow_->InvalidateRows();
    std::wstring err;
    if (!ConfigService::Save(config_, &err) && mainWindow_ && mainWindow_->IsVisible()) {
        std::wstring msg = std::wstring(AppBranding::T(
            L"\u4FDD\u5B58\u914D\u7F6E\u5931\u8D25\uFF0C\u8BF7\u68C0\u67E5\u7A0B\u5E8F\u6240\u5728\u76EE\u5F55\u662F\u5426\u6709\u5199\u5165\u6743\u9650\uFF1A\n",
            L"Failed to save config. Check folder write permissions:\n")) + err;
        MessageBoxW(mainWindow_->Hwnd(), msg.c_str(),
                    AppBranding::T(L"\u4FDD\u5B58\u5931\u8D25", L"Save Failed"),
                    MB_OK | MB_ICONWARNING);
    }
    if (hotkeyManager_) hotkeyManager_->ApplyConfig(config_);
}

void AppController::OnThemeChanged() {
    if (mainWindow_) mainWindow_->OnThemeChanged();
    if (volumeOsd_) volumeOsd_->OnThemeChanged();
}

void AppController::ExitApplication() {
    if (isExiting_) return;
    isExiting_ = true;
    if (hotkeyManager_) hotkeyManager_.reset();
    if (trayService_) trayService_.reset();
    if (volumeOsd_) volumeOsd_.reset();
    if (mainWindow_) {
        mainWindow_->CloseForExit();
        mainWindow_.reset();
    }
    PostQuitMessage(0);
}

std::wstring AppController::FindConflictDescription(const HotkeyBinding& candidate,
                                                    std::wstring_view excludeCustomId,
                                                    std::wstring_view excludeBuiltInId) const {
    if (!candidate.IsValid()) return {};
    for (const auto& act : config_.builtInActions) {
        if (!excludeBuiltInId.empty() && act.actionId == excludeBuiltInId) continue;
        if (act.hotkey.EqualsBinding(candidate)) return AppConfig::GetBuiltInTitle(act.actionId);
    }
    for (const auto& entry : config_.customHotkeys) {
        if (!excludeCustomId.empty() && entry.id == excludeCustomId) continue;
        if (entry.hotkey.EqualsBinding(candidate)) return entry.name;
    }
    return {};
}

void AppController::OnHotkeyTriggered(const HotkeyAction& action) {
    if (action.isCustom) {
        AppLauncher::LaunchOrActivate(action.entry);
    } else {
        ExecuteBuiltInAction(action.actionId);
    }
}

void AppController::ExecuteBuiltInAction(std::wstring_view actionId) {
    if (actionId == BuiltInActionIds::WindowThreeQuarters) {
        WindowManager::ResizeForegroundWindow(0.75);
    } else if (actionId == BuiltInActionIds::WindowTwoThirds) {
        WindowManager::ResizeForegroundWindow(2.0 / 3.0);
    } else if (actionId == BuiltInActionIds::VolumeDown) {
        VolumeResult res = CoreAudioVolume::AdjustPercent(-4);
        if (res.success && config_.showVolumeOsd) {
            ShowVolumeOsd(res.percent, res.isMuted);
        }
    } else if (actionId == BuiltInActionIds::VolumeUp) {
        VolumeResult res = CoreAudioVolume::AdjustPercent(4);
        if (res.success && config_.showVolumeOsd) {
            ShowVolumeOsd(res.percent, res.isMuted);
        }
    }
}

void AppController::ShowVolumeOsd(int percent, bool isMuted) {
    if (!volumeOsd_) {
        volumeOsd_ = std::make_unique<VolumeOsdWindow>();
    }
    volumeOsd_->ShowVolume(percent, isMuted);
}

} // namespace keyvoke
