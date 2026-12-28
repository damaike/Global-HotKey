#pragma once

#include "models.h"
#include <array>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace keyvoke {

struct HotkeyAction {
    std::wstring tag;
    std::wstring actionId;
    bool isCustom = false;
    CustomHotkeyEntry entry;
};

class HotkeyManager {
public:
    using TriggerCallback = std::function<void(const HotkeyAction&)>;

    HotkeyManager();
    ~HotkeyManager();

    HotkeyManager(const HotkeyManager&) = delete;
    HotkeyManager& operator=(const HotkeyManager&) = delete;

    void SetCallback(TriggerCallback cb) { callback_ = std::move(cb); }
    void SetPaused(bool paused);
    bool IsPaused() const { return isPaused_; }

    void ApplyConfig(const AppConfig& config);
    void UnregisterAll();

    const std::unordered_map<std::wstring, std::wstring>& RegistrationErrors() const {
        return registrationErrors_;
    }

private:
    struct HookBinding {
        uint32_t generation = 0;
        uint32_t actionIndex = 0;
        uint32_t modifiers = 0;
        bool allowRepeat = false;
        bool isPressed = false;
    };

    static constexpr UINT WM_APP_HOOK_HOTKEY = WM_APP + 42;

    void RegisterSingle(HotkeyAction action, const HotkeyBinding& binding, bool allowRepeat);
    void EnsureHookInstalled();
    void UninstallHook();
    void DispatchAction(const HotkeyAction& action);

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);
    static uint32_t GetLiveModifiers();

    static HotkeyManager* s_instance_;

    HWND hwnd_ = nullptr;
    HHOOK keyboardHook_ = nullptr;
    TriggerCallback callback_;
    std::unordered_map<int, HotkeyAction> registered_;
    std::unordered_map<std::wstring, std::wstring> registrationErrors_;

    // O(1) lookup by vkCode (0..255) for zero-overhead LL keyboard hook
    std::array<std::vector<HookBinding>, 256> hookBuckets_;
    std::vector<HotkeyAction> hookActions_;
    bool hasHookBindings_ = false;
    uint32_t generation_ = 1;

    int nextId_ = 1000;
    bool isPaused_ = false;
    const AppConfig* lastConfig_ = nullptr;
};

} // namespace keyvoke
