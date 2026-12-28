#pragma once

#include "common.h"
#include <cstdint>
#include <string>
#include <vector>

namespace keyvoke {

struct HotkeyBinding {
    static constexpr uint32_t kModAlt = 0x0001;
    static constexpr uint32_t kModControl = 0x0002;
    static constexpr uint32_t kModShift = 0x0004;
    static constexpr uint32_t kModWin = 0x0008;

    uint32_t modifiers = 0;
    uint32_t virtualKey = 0;

    HotkeyBinding() = default;
    HotkeyBinding(uint32_t mods, uint32_t vk) : modifiers(mods), virtualKey(vk) {}

    bool IsValid() const { return virtualKey != 0 && modifiers != 0; }
    bool EqualsBinding(const HotkeyBinding& other) const {
        return modifiers == other.modifiers && virtualKey == other.virtualKey;
    }

    std::wstring DisplayText() const;
    static std::wstring GetVirtualKeyDisplayName(uint32_t vk);
    static bool IsModifierVirtualKey(uint32_t vk);
    static bool TryParse(std::wstring_view text, HotkeyBinding& out);
    static int CompareForSort(const HotkeyBinding& a, const HotkeyBinding& b);
    static std::wstring FormatModifierPreview(uint32_t mods);
};

namespace BuiltInActionIds {
    inline constexpr const wchar_t* WindowTwoThirds = L"WindowTwoThirds";
    inline constexpr const wchar_t* WindowThreeQuarters = L"WindowThreeQuarters";
    inline constexpr const wchar_t* VolumeDown = L"VolumeDown";
    inline constexpr const wchar_t* VolumeUp = L"VolumeUp";
}

namespace TargetKinds {
    inline constexpr const wchar_t* StartMenu = L"StartMenu";
    inline constexpr const wchar_t* EdgePwa = L"EdgePwa";
    inline constexpr const wchar_t* ChromePwa = L"ChromePwa";
    inline constexpr const wchar_t* Uwp = L"Uwp";
    inline constexpr const wchar_t* File = L"File";

    const wchar_t* GetDisplayLabel(std::wstring_view kind);
    bool IsPwaAumid(std::wstring_view aumid);
    bool IsSystemUwpAumid(std::wstring_view aumid);
}

namespace CustomSortModes {
    inline constexpr const wchar_t* Default = L"";
    inline constexpr const wchar_t* Name = L"Name";
    inline constexpr const wchar_t* Hotkey = L"Hotkey";
}

struct BuiltInActionConfig {
    std::wstring actionId;
    bool enabled = true;
    HotkeyBinding hotkey;
};

struct CustomHotkeyEntry {
    std::wstring id;
    std::wstring name;
    std::wstring kind = TargetKinds::StartMenu;
    std::wstring target;
    std::wstring arguments;
    std::wstring workingDirectory;
    std::wstring appUserModelId;
    std::wstring executablePath;
    std::wstring iconPath;
    int iconIndex = 0;
    bool enabled = true;
    HotkeyBinding hotkey;

    static std::wstring GenerateId();
    std::wstring Subtitle() const;
    std::wstring NameInitial() const;
};

struct AppConfig {
    bool showVolumeOsd = true;
    std::vector<BuiltInActionConfig> builtInActions;
    std::vector<CustomHotkeyEntry> customHotkeys;
    bool startMinimizedToTray = false;
    std::wstring customSortBy;
    bool customSortDescending = false;

    static AppConfig CreateDefault();
    static HotkeyBinding GetDefaultBuiltInHotkey(std::wstring_view actionId);
    static std::wstring GetBuiltInTitle(std::wstring_view actionId);
    static std::wstring GetBuiltInDescription(std::wstring_view actionId);
    void EnsureBuiltInDefaults();
};

struct DiscoverableApp {
    std::wstring name;
    std::wstring kind;
    std::wstring target;
    std::wstring arguments;
    std::wstring workingDirectory;
    std::wstring appUserModelId;
    std::wstring executablePath;
    std::wstring iconPath;
    int iconIndex = 0;
    // Bitmask per token: bit 0..25 = 'A'..'Z', bit 26..35 = '0'..'9'
    std::vector<uint64_t> searchTokens;
    std::wstring cachedSubtitle;

    const wchar_t* KindLabel() const { return TargetKinds::GetDisplayLabel(kind); }
    const std::wstring& Subtitle() const { return cachedSubtitle; }
    void UpdateSubtitle();
};

} // namespace keyvoke
