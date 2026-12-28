#include "hotkey_manager.h"
#include "branding.h"

namespace keyvoke {

HotkeyManager* HotkeyManager::s_instance_ = nullptr;

namespace {
constexpr const wchar_t* kSinkClassName = L"KeyVoke_MessageSink";
}

HotkeyManager::HotkeyManager() {
    s_instance_ = this;
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = kSinkClassName;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(0, kSinkClassName, L"KeyVoke_MessageSink", 0,
                            0, 0, 0, 0, HWND_MESSAGE, nullptr, hInst, this);
}

HotkeyManager::~HotkeyManager() {
    UnregisterAll();
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (s_instance_ == this) s_instance_ = nullptr;
}

void HotkeyManager::SetPaused(bool paused) {
    if (isPaused_ == paused) return;
    isPaused_ = paused;
    if (isPaused_) {
        UnregisterAll();
    } else if (lastConfig_) {
        ApplyConfig(*lastConfig_);
    }
}

void HotkeyManager::ApplyConfig(const AppConfig& config) {
    lastConfig_ = &config;
    UnregisterAll();
    registrationErrors_.clear();

    if (isPaused_ || !hwnd_) return;

    for (const auto& act : config.builtInActions) {
        if (!act.enabled || !act.hotkey.IsValid()) continue;
        HotkeyAction action;
        action.tag = L"builtin:" + act.actionId;
        action.actionId = act.actionId;
        action.isCustom = false;
        bool allowRepeat = (act.actionId == BuiltInActionIds::VolumeDown ||
                            act.actionId == BuiltInActionIds::VolumeUp);
        RegisterSingle(std::move(action), act.hotkey, allowRepeat);
    }

    for (const auto& entry : config.customHotkeys) {
        if (!entry.enabled || !entry.hotkey.IsValid()) continue;
        HotkeyAction action;
        action.tag = L"custom:" + entry.id;
        action.isCustom = true;
        action.entry = entry;
        RegisterSingle(std::move(action), entry.hotkey, false);
    }

    if (hasHookBindings_) {
        EnsureHookInstalled();
    } else {
        UninstallHook();
    }
}

void HotkeyManager::RegisterSingle(HotkeyAction action, const HotkeyBinding& binding, bool allowRepeat) {
    int id = nextId_++;
    UINT mods = binding.modifiers;
    if (!allowRepeat) mods |= MOD_NOREPEAT;

    if (RegisterHotKey(hwnd_, id, mods, binding.virtualKey)) {
        registered_.emplace(id, std::move(action));
    } else if (binding.virtualKey < 256) {
        uint32_t actionIdx = static_cast<uint32_t>(hookActions_.size());
        hookActions_.push_back(std::move(action));
        HookBinding hb;
        hb.generation = generation_;
        hb.actionIndex = actionIdx;
        hb.modifiers = binding.modifiers;
        hb.allowRepeat = allowRepeat;
        hb.isPressed = false;
        hookBuckets_[binding.virtualKey].push_back(hb);
        hasHookBindings_ = true;
    } else {
        registrationErrors_[action.tag] = AppBranding::T(
            L"\u5FEB\u6377\u952E\u5DF2\u88AB\u7CFB\u7EDF\u6216\u5176\u4ED6\u5E94\u7528\u5360\u7528",
            L"Hotkey is already in use by the system or another app");
    }
}

void HotkeyManager::EnsureHookInstalled() {
    if (keyboardHook_) return;
    keyboardHook_ = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboardProc, GetModuleHandleW(nullptr), 0);
    if (!keyboardHook_) {
        for (const auto& act : hookActions_) {
            registrationErrors_[act.tag] = AppBranding::T(
                L"\u5FEB\u6377\u952E\u5DF2\u88AB\u7CFB\u7EDF\u6216\u5176\u4ED6\u5E94\u7528\u5360\u7528",
                L"Hotkey is already in use by the system or another app");
        }
    }
}

void HotkeyManager::UninstallHook() {
    if (keyboardHook_) {
        UnhookWindowsHookEx(keyboardHook_);
        keyboardHook_ = nullptr;
    }
}

void HotkeyManager::UnregisterAll() {
    ++generation_;
    UninstallHook();
    if (hasHookBindings_) {
        for (auto& b : hookBuckets_) b.clear();
        hookActions_.clear();
        hasHookBindings_ = false;
    }
    if (hwnd_) {
        for (const auto& kv : registered_) {
            UnregisterHotKey(hwnd_, kv.first);
        }
    }
    registered_.clear();
    nextId_ = 1000;
}

void HotkeyManager::DispatchAction(const HotkeyAction& action) {
    if (callback_) callback_(action);
}

uint32_t HotkeyManager::GetLiveModifiers() {
    uint32_t mods = 0;
    if (GetAsyncKeyState(VK_CONTROL) & 0x8000) mods |= HotkeyBinding::kModControl;
    if (GetAsyncKeyState(VK_MENU) & 0x8000) mods |= HotkeyBinding::kModAlt;
    if (GetAsyncKeyState(VK_SHIFT) & 0x8000) mods |= HotkeyBinding::kModShift;
    if ((GetAsyncKeyState(VK_LWIN) & 0x8000) || (GetAsyncKeyState(VK_RWIN) & 0x8000)) {
        mods |= HotkeyBinding::kModWin;
    }
    return mods;
}

LRESULT CALLBACK HotkeyManager::LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    HotkeyManager* self = s_instance_;
    if (nCode >= 0 && self && !self->isPaused_ && self->hasHookBindings_) {
        const auto* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        if (kb->vkCode < 256 && (kb->flags & LLKHF_INJECTED) == 0) {
            auto& bucket = self->hookBuckets_[kb->vkCode];
            if (!bucket.empty()) {
                if (wParam == WM_KEYUP || wParam == WM_SYSKEYUP) {
                    for (auto& hb : bucket) hb.isPressed = false;
                } else if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) {
                    uint32_t currentMods = GetLiveModifiers();
                    for (auto& hb : bucket) {
                        if (hb.modifiers == currentMods) {
                            bool shouldFire = hb.allowRepeat || !hb.isPressed;
                            hb.isPressed = true;

                            // Prevent Start Menu pop-up when releasing Win key after swallowing a Win+Key combo
                            if (hb.modifiers & HotkeyBinding::kModWin) {
                                keybd_event(0xE8, 0, KEYEVENTF_KEYUP, 0);
                            }

                            if (shouldFire && self->hwnd_) {
                                PostMessageW(self->hwnd_, WM_APP_HOOK_HOTKEY,
                                             static_cast<WPARAM>(hb.generation),
                                             static_cast<LPARAM>(hb.actionIndex));
                            }
                            return 1;
                        }
                    }
                }
            }
        }
    }
    return CallNextHookEx(self ? self->keyboardHook_ : nullptr, nCode, wParam, lParam);
}

LRESULT CALLBACK HotkeyManager::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }

    auto* self = reinterpret_cast<HotkeyManager*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self) {
        if (msg == WM_HOTKEY) {
            auto it = self->registered_.find(static_cast<int>(wParam));
            if (it != self->registered_.end()) {
                // Copy action in case callback mutates registrations
                HotkeyAction copy = it->second;
                self->DispatchAction(copy);
                return 0;
            }
        } else if (msg == WM_APP_HOOK_HOTKEY) {
            uint32_t gen = static_cast<uint32_t>(wParam);
            uint32_t idx = static_cast<uint32_t>(lParam);
            if (!self->isPaused_ && gen == self->generation_ && idx < self->hookActions_.size()) {
                HotkeyAction copy = self->hookActions_[idx];
                self->DispatchAction(copy);
            }
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace keyvoke
