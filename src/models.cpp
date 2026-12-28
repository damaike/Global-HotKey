#include "models.h"
#include "branding.h"

namespace keyvoke {

namespace {

int CountModifiers(uint32_t mods) {
    int count = 0;
    if (mods & HotkeyBinding::kModControl) ++count;
    if (mods & HotkeyBinding::kModAlt) ++count;
    if (mods & HotkeyBinding::kModShift) ++count;
    if (mods & HotkeyBinding::kModWin) ++count;
    return count;
}

int GetModifierOrderRank(uint32_t mods) {
    int rank = 0;
    if (mods & HotkeyBinding::kModControl) rank = (rank << 3) | 1;
    if (mods & HotkeyBinding::kModAlt) rank = (rank << 3) | 2;
    if (mods & HotkeyBinding::kModShift) rank = (rank << 3) | 3;
    if (mods & HotkeyBinding::kModWin) rank = (rank << 3) | 4;
    return rank;
}

int GetPrimaryKeyCategory(uint32_t vk) {
    if (vk >= 0x41 && vk <= 0x5A) return 1; // A-Z
    if ((vk >= 0x30 && vk <= 0x39) || (vk >= 0x60 && vk <= 0x69)) return 2; // 0-9 / Num0-9
    if ((vk >= 0xBA && vk <= 0xC0) || (vk >= 0xDB && vk <= 0xDF) ||
        vk == 0xE2 || vk == 0x6A || vk == 0x6B || vk == 0x6D || vk == 0x6E || vk == 0x6F) {
        return 3; // Punctuation
    }
    if (vk >= 0x25 && vk <= 0x28) return 4; // Arrows
    if (vk >= 0x70 && vk <= 0x87) return 5; // F1-F24
    return 6; // Other
}

int GetPrimaryKeySubOrder(uint32_t vk) {
    if (vk >= 0x30 && vk <= 0x39) return static_cast<int>(vk - 0x30);
    if (vk >= 0x60 && vk <= 0x69) return 100 + static_cast<int>(vk - 0x60);
    return static_cast<int>(vk);
}

uint32_t ParseVirtualKeyName(std::wstring_view upper) {
    if (upper.size() == 1) {
        wchar_t c = upper[0];
        if (c >= L'0' && c <= L'9') return static_cast<uint32_t>(c);
        if (c >= L'A' && c <= L'Z') return static_cast<uint32_t>(c);
        switch (c) {
            case L';': return 0xBA;
            case L'=': return 0xBB;
            case L',': return 0xBC;
            case L'-': return 0xBD;
            case L'.': return 0xBE;
            case L'/': return 0xBF;
            case L'`': return 0xC0;
            case L'[': return 0xDB;
            case L'\\': return 0xDC;
            case L']': return 0xDD;
            case L'\'': return 0xDE;
        }
    }

    if (upper.size() >= 2 && upper.size() <= 3 && upper[0] == L'F') {
        int num = 0;
        bool ok = true;
        for (size_t i = 1; i < upper.size(); ++i) {
            if (upper[i] < L'0' || upper[i] > L'9') { ok = false; break; }
            num = num * 10 + (upper[i] - L'0');
        }
        if (ok && num >= 1 && num <= 24) return static_cast<uint32_t>(0x70 + num - 1);
    }

    if (upper.size() == 4 && upper.substr(0, 3) == L"NUM") {
        wchar_t n = upper[3];
        if (n >= L'0' && n <= L'9') return static_cast<uint32_t>(0x60 + (n - L'0'));
        if (n == L'*') return 0x6A;
        if (n == L'+') return 0x6B;
        if (n == L'-') return 0x6D;
        if (n == L'.') return 0x6E;
        if (n == L'/') return 0x6F;
    }

    if (upper.size() > 3 && upper.substr(0, 3) == L"VK_") {
        uint32_t hex = 0;
        bool ok = true;
        for (size_t i = 3; i < upper.size(); ++i) {
            wchar_t c = upper[i];
            if (c >= L'0' && c <= L'9') hex = (hex << 4) | static_cast<uint32_t>(c - L'0');
            else if (c >= L'A' && c <= L'F') hex = (hex << 4) | static_cast<uint32_t>(c - L'A' + 10);
            else { ok = false; break; }
        }
        if (ok && hex != 0) return hex;
    }

    if (upper == L"SPACE") return 0x20;
    if (upper == L"TAB") return 0x09;
    if (upper == L"ENTER" || upper == L"RETURN") return 0x0D;
    if (upper == L"BACKSPACE" || upper == L"BACK") return 0x08;
    if (upper == L"ESC" || upper == L"ESCAPE") return 0x1B;
    if (upper == L"PGUP" || upper == L"PAGEUP" || upper == L"PRIOR") return 0x21;
    if (upper == L"PGDN" || upper == L"PAGEDOWN" || upper == L"NEXT") return 0x22;
    if (upper == L"END") return 0x23;
    if (upper == L"HOME") return 0x24;
    if (upper == L"LEFT") return 0x25;
    if (upper == L"UP") return 0x26;
    if (upper == L"RIGHT") return 0x27;
    if (upper == L"DOWN") return 0x28;
    if (upper == L"INS" || upper == L"INSERT") return 0x2D;
    if (upper == L"DEL" || upper == L"DELETE") return 0x2E;
    if (upper == L"SNAPSHOT" || upper == L"PRINTSCREEN") return 0x2C;
    if (upper == L"PAUSE") return 0x13;
    if (upper == L"CAPITAL" || upper == L"CAPSLOCK") return 0x14;
    if (upper == L"NUMLOCK") return 0x90;
    if (upper == L"SCROLL") return 0x91;
    return 0;
}

} // namespace

std::wstring HotkeyBinding::FormatModifierPreview(uint32_t mods) {
    std::wstring res;
    auto add = [&](const wchar_t* tok) {
        if (!res.empty()) res += L" + ";
        res += tok;
    };
    if (mods & kModControl) add(L"Ctrl");
    if (mods & kModAlt) add(L"Alt");
    if (mods & kModShift) add(L"Shift");
    if (mods & kModWin) add(L"Win");
    return res;
}

std::wstring HotkeyBinding::DisplayText() const {
    if (!IsValid()) return L"\u672A\u8BBE\u7F6E"; // 未设置 (consistent with YAML/UI)
    std::wstring res = FormatModifierPreview(modifiers);
    if (virtualKey != 0) {
        if (!res.empty()) res += L" + ";
        res += GetVirtualKeyDisplayName(virtualKey);
    }
    return res;
}

std::wstring HotkeyBinding::GetVirtualKeyDisplayName(uint32_t vk) {
    if (vk >= 0x30 && vk <= 0x39) return std::wstring(1, static_cast<wchar_t>(vk));
    if (vk >= 0x41 && vk <= 0x5A) return std::wstring(1, static_cast<wchar_t>(vk));
    if (vk >= 0x70 && vk <= 0x87) return L"F" + UIntToWStr(vk - 0x70 + 1);
    if (vk >= 0x60 && vk <= 0x69) return L"Num" + UIntToWStr(vk - 0x60);

    switch (vk) {
        case 0x20: return L"Space";
        case 0x09: return L"Tab";
        case 0x0D: return L"Enter";
        case 0x08: return L"Backspace";
        case 0x1B: return L"Esc";
        case 0x21: return L"PgUp";
        case 0x22: return L"PgDn";
        case 0x23: return L"End";
        case 0x24: return L"Home";
        case 0x25: return L"Left";
        case 0x26: return L"Up";
        case 0x27: return L"Right";
        case 0x28: return L"Down";
        case 0x2D: return L"Ins";
        case 0x2E: return L"Del";
        case 0xBA: return L";";
        case 0xBB: return L"=";
        case 0xBC: return L",";
        case 0xBD: return L"-";
        case 0xBE: return L".";
        case 0xBF: return L"/";
        case 0xC0: return L"`";
        case 0xDB: return L"[";
        case 0xDC: return L"\\";
        case 0xDD: return L"]";
        case 0xDE: return L"'";
        case 0x6A: return L"Num*";
        case 0x6B: return L"Num+";
        case 0x6D: return L"Num-";
        case 0x6E: return L"Num.";
        case 0x6F: return L"Num/";
        default: {
            static constexpr wchar_t kHex[] = L"0123456789ABCDEF";
            wchar_t buf[6] = { L'V', L'K', L'_', kHex[(vk >> 4) & 0xF], kHex[vk & 0xF], L'\0' };
            return buf;
        }
    }
}

bool HotkeyBinding::IsModifierVirtualKey(uint32_t vk) {
    return vk == 0x10 || vk == 0x11 || vk == 0x12 ||
           vk == 0xA0 || vk == 0xA1 ||
           vk == 0xA2 || vk == 0xA3 ||
           vk == 0xA4 || vk == 0xA5 ||
           vk == 0x5B || vk == 0x5C;
}

bool HotkeyBinding::TryParse(std::wstring_view text, HotkeyBinding& out) {
    out = HotkeyBinding();
    std::wstring_view trimmed = TrimWideView(text);
    if (trimmed.empty() || trimmed == L"\u672A\u8BBE\u7F6E") return false;

    uint32_t mods = 0;
    uint32_t vk = 0;

    size_t pos = 0;
    while (pos <= trimmed.size()) {
        size_t plus = trimmed.find(L'+', pos);
        std::wstring_view part = (plus == std::wstring_view::npos)
            ? trimmed.substr(pos)
            : trimmed.substr(pos, plus - pos);
        part = TrimWideView(part);
        if (!part.empty()) {
            std::wstring upper(part);
            for (wchar_t& c : upper) c = ToUpperAscii(c);
            if (upper == L"CTRL" || upper == L"CONTROL") mods |= kModControl;
            else if (upper == L"ALT") mods |= kModAlt;
            else if (upper == L"SHIFT") mods |= kModShift;
            else if (upper == L"WIN" || upper == L"WINDOWS" || upper == L"META") mods |= kModWin;
            else {
                uint32_t parsed = ParseVirtualKeyName(upper);
                if (parsed == 0) return false;
                vk = parsed;
            }
        }
        if (plus == std::wstring_view::npos) break;
        pos = plus + 1;
    }

    if (mods == 0 || vk == 0) return false;
    out.modifiers = mods;
    out.virtualKey = vk;
    return true;
}

int HotkeyBinding::CompareForSort(const HotkeyBinding& a, const HotkeyBinding& b) {
    bool aValid = a.IsValid();
    bool bValid = b.IsValid();
    if (!aValid && !bValid) return 0;
    if (!aValid) return 1;
    if (!bValid) return -1;

    int aModCount = CountModifiers(a.modifiers);
    int bModCount = CountModifiers(b.modifiers);
    if (aModCount != bModCount) return aModCount < bModCount ? -1 : 1;

    int aRank = GetModifierOrderRank(a.modifiers);
    int bRank = GetModifierOrderRank(b.modifiers);
    if (aRank != bRank) return aRank < bRank ? -1 : 1;

    int aCat = GetPrimaryKeyCategory(a.virtualKey);
    int bCat = GetPrimaryKeyCategory(b.virtualKey);
    if (aCat != bCat) return aCat < bCat ? -1 : 1;

    int aSub = GetPrimaryKeySubOrder(a.virtualKey);
    int bSub = GetPrimaryKeySubOrder(b.virtualKey);
    if (aSub != bSub) return aSub < bSub ? -1 : 1;

    std::wstring na = GetVirtualKeyDisplayName(a.virtualKey);
    std::wstring nb = GetVirtualKeyDisplayName(b.virtualKey);
    return CompareStringOrdinal(na.data(), static_cast<int>(na.size()),
                                nb.data(), static_cast<int>(nb.size()), TRUE) - CSTR_EQUAL;
}

const wchar_t* TargetKinds::GetDisplayLabel(std::wstring_view kind) {
    if (kind == EdgePwa || kind == ChromePwa) return L"PWA";
    if (kind == Uwp) return AppBranding::T(L"\u7CFB\u7EDF\u5E94\u7528", L"System");
    if (kind == File) return AppBranding::T(L"\u6587\u4EF6", L"File");
    return AppBranding::T(L"\u5E94\u7528", L"App");
}

bool TargetKinds::IsPwaAumid(std::wstring_view aumid) {
    if (aumid.empty()) return false;
    if (FindIgnoreCase(aumid, L"_crx_") >= 0) return true;

    size_t bang = aumid.find(L'!');
    size_t searchEnd = (bang != std::wstring_view::npos && bang > 0) ? bang : (aumid.size() - 1);
    size_t underscore = aumid.rfind(L'_', searchEnd);
    if (bang != std::wstring_view::npos && bang > 0 && underscore != std::wstring_view::npos && underscore > 9) {
        size_t dash = aumid.rfind(L'-', underscore - 1);
        if (dash != std::wstring_view::npos && dash > 0 && (underscore - dash - 1) == 8) {
            bool allHex = true;
            for (size_t i = dash + 1; i < underscore; ++i) {
                wchar_t c = aumid[i];
                bool isHex = (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'F') || (c >= L'a' && c <= L'f');
                if (!isHex) { allHex = false; break; }
            }
            if (allHex) return true;
        }
    }
    return false;
}

bool TargetKinds::IsSystemUwpAumid(std::wstring_view aumid) {
    if (aumid.empty()) return false;
    return StartsWithIgnoreCase(aumid, L"Microsoft.") ||
           StartsWithIgnoreCase(aumid, L"MicrosoftWindows.") ||
           StartsWithIgnoreCase(aumid, L"Windows.");
}

std::wstring CustomHotkeyEntry::GenerateId() {
    // Fast 128-bit xorshift128+ seeded once per thread (avoids 1000 COM CoCreateGuid syscalls during batch import)
    thread_local uint64_t s0 = 0;
    thread_local uint64_t s1 = 0;
    if (s0 == 0 && s1 == 0) {
        LARGE_INTEGER qpc{};
        QueryPerformanceCounter(&qpc);
        s0 = static_cast<uint64_t>(qpc.QuadPart) ^ (static_cast<uint64_t>(GetCurrentProcessId()) << 32) ^ 0x9E3779B97F4A7C15ULL;
        s1 = static_cast<uint64_t>(GetTickCount64()) ^ (static_cast<uint64_t>(GetCurrentThreadId()) << 16) ^ 0xBF58476D1CE4E5B9ULL;
        if (s0 == 0) s0 = 1;
    }
    auto next64 = [&]() -> uint64_t {
        uint64_t x = s0;
        uint64_t y = s1;
        s0 = y;
        x ^= x << 23;
        s1 = x ^ y ^ (x >> 17) ^ (y >> 26);
        return s1 + y;
    };
    uint64_t hi = next64();
    uint64_t lo = next64();
    static constexpr wchar_t kHex[] = L"0123456789abcdef";
    wchar_t buf[32];
    for (int i = 0; i < 16; ++i) {
        buf[i] = kHex[(hi >> ((15 - i) * 4)) & 0xF];
        buf[16 + i] = kHex[(lo >> ((15 - i) * 4)) & 0xF];
    }
    return std::wstring(buf, 32);
}

std::wstring CustomHotkeyEntry::Subtitle() const {
    if (kind == TargetKinds::File) return target;
    if (!executablePath.empty()) return GetFileName(executablePath);
    return target;
}

std::wstring CustomHotkeyEntry::NameInitial() const {
    if (name.empty()) return L"?";
    wchar_t c = ToUpperAscii(name[0]);
    return std::wstring(1, c);
}

HotkeyBinding AppConfig::GetDefaultBuiltInHotkey(std::wstring_view actionId) {
    if (actionId == BuiltInActionIds::WindowTwoThirds) return HotkeyBinding(HotkeyBinding::kModWin, 0x78);     // Win + F9
    if (actionId == BuiltInActionIds::WindowThreeQuarters) return HotkeyBinding(HotkeyBinding::kModWin, 0x79); // Win + F10
    if (actionId == BuiltInActionIds::VolumeDown) return HotkeyBinding(HotkeyBinding::kModWin, 0x7A);          // Win + F11
    if (actionId == BuiltInActionIds::VolumeUp) return HotkeyBinding(HotkeyBinding::kModWin, 0x7B);            // Win + F12
    return {};
}

std::wstring AppConfig::GetBuiltInTitle(std::wstring_view actionId) {
    if (actionId == BuiltInActionIds::WindowTwoThirds)
        return AppBranding::T(L"\u7A97\u53E3\u5C45\u4E2D \u00B7 2/3 \u5BBD", L"Center Window \u00B7 2/3 Width");
    if (actionId == BuiltInActionIds::WindowThreeQuarters)
        return AppBranding::T(L"\u7A97\u53E3\u5C45\u4E2D \u00B7 3/4 \u5BBD", L"Center Window \u00B7 3/4 Width");
    if (actionId == BuiltInActionIds::VolumeDown)
        return AppBranding::T(L"\u51CF\u5C0F\u97F3\u91CF 4%", L"Volume Down 4%");
    if (actionId == BuiltInActionIds::VolumeUp)
        return AppBranding::T(L"\u589E\u5927\u97F3\u91CF 4%", L"Volume Up 4%");
    return std::wstring(actionId);
}

std::wstring AppConfig::GetBuiltInDescription(std::wstring_view actionId) {
    if (actionId == BuiltInActionIds::WindowTwoThirds)
        return AppBranding::T(
            L"\u5782\u76F4\u6491\u6EE1\u5DE5\u4F5C\u533A\uFF0C\u5C45\u4E2D\u5E76\u8BBE\u4E3A 2/3 \u5BBD\uFF1B\u518D\u6B21\u6309\u4E0B\u6062\u590D\u539F\u5927\u5C0F\u4E0E\u4F4D\u7F6E",
            L"Fill workspace height, center horizontally at 2/3 width; press again to restore");
    if (actionId == BuiltInActionIds::WindowThreeQuarters)
        return AppBranding::T(
            L"\u5782\u76F4\u6491\u6EE1\u5DE5\u4F5C\u533A\uFF0C\u5C45\u4E2D\u5E76\u8BBE\u4E3A 3/4 \u5BBD\uFF1B\u518D\u6B21\u6309\u4E0B\u6062\u590D\u539F\u5927\u5C0F\u4E0E\u4F4D\u7F6E",
            L"Fill workspace height, center horizontally at 3/4 width; press again to restore");
    if (actionId == BuiltInActionIds::VolumeDown)
        return AppBranding::T(
            L"\u7CFB\u7EDF\u4E3B\u97F3\u91CF\u6570\u503C\u7CBE\u786E\u964D\u4F4E 4%",
            L"Decrease master system volume by 4%");
    if (actionId == BuiltInActionIds::VolumeUp)
        return AppBranding::T(
            L"\u7CFB\u7EDF\u4E3B\u97F3\u91CF\u6570\u503C\u7CBE\u786E\u63D0\u9AD8 4%\uFF08\u9759\u97F3\u65F6\u81EA\u52A8\u53D6\u6D88\u9759\u97F3\uFF09",
            L"Increase master system volume by 4% (auto-unmutes if muted)");
    return {};
}

AppConfig AppConfig::CreateDefault() {
    AppConfig cfg;
    cfg.EnsureBuiltInDefaults();
    return cfg;
}

void AppConfig::EnsureBuiltInDefaults() {
    static constexpr const wchar_t* kIds[] = {
        BuiltInActionIds::WindowTwoThirds,
        BuiltInActionIds::WindowThreeQuarters,
        BuiltInActionIds::VolumeDown,
        BuiltInActionIds::VolumeUp
    };

    bool alreadyOrdered = (builtInActions.size() == 4 &&
                           builtInActions[0].actionId == kIds[0] &&
                           builtInActions[1].actionId == kIds[1] &&
                           builtInActions[2].actionId == kIds[2] &&
                           builtInActions[3].actionId == kIds[3]);
    if (!alreadyOrdered) {
        std::vector<BuiltInActionConfig> ordered;
        ordered.reserve(builtInActions.size() + 4);
        std::vector<bool> used(builtInActions.size(), false);

        for (const wchar_t* id : kIds) {
            int found = -1;
            for (size_t i = 0; i < builtInActions.size(); ++i) {
                if (!used[i] && builtInActions[i].actionId == id) {
                    found = static_cast<int>(i);
                    break;
                }
            }
            if (found >= 0) {
                used[static_cast<size_t>(found)] = true;
                ordered.push_back(std::move(builtInActions[static_cast<size_t>(found)]));
            } else {
                BuiltInActionConfig act;
                act.actionId = id;
                act.enabled = true;
                act.hotkey = GetDefaultBuiltInHotkey(id);
                ordered.push_back(std::move(act));
            }
        }

        for (size_t i = 0; i < builtInActions.size(); ++i) {
            if (!used[i]) ordered.push_back(std::move(builtInActions[i]));
        }
        builtInActions = std::move(ordered);
    }

    // Auto-migrate previously saved Edge/Chrome AppX PWA or third-party MSIX entries from Uwp
    for (auto& entry : customHotkeys) {
        if (entry.id.empty()) entry.id = CustomHotkeyEntry::GenerateId();
        if (entry.kind == TargetKinds::Uwp && !entry.appUserModelId.empty()) {
            if (TargetKinds::IsPwaAumid(entry.appUserModelId)) {
                entry.kind = StartsWithIgnoreCase(entry.appUserModelId, L"Chrome")
                    ? TargetKinds::ChromePwa
                    : TargetKinds::EdgePwa;
            } else if (!TargetKinds::IsSystemUwpAumid(entry.appUserModelId)) {
                entry.kind = TargetKinds::StartMenu;
            }
        }
    }
}

void DiscoverableApp::UpdateSubtitle() {
    if (!executablePath.empty()) {
        cachedSubtitle = GetFileName(executablePath);
    } else if (!target.empty()) {
        cachedSubtitle = target;
    } else {
        cachedSubtitle = KindLabel();
    }
}

} // namespace keyvoke
