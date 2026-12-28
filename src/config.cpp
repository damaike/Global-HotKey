#include "config.h"
#include "branding.h"
#include "common.h"
#include "guids.h"
#include <shlobj.h>
#include <unordered_map>

namespace keyvoke {

namespace {

bool ReadAllFileBytes(const std::wstring& path, std::string& out, uint64_t maxBytes = 0, std::wstring* err = nullptr) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        if (err) *err = L"Failed to open file.";
        return false;
    }
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0) {
        CloseHandle(h);
        if (err) *err = L"Failed to query file size.";
        return false;
    }
    if (maxBytes > 0 && static_cast<uint64_t>(sz.QuadPart) > maxBytes) {
        CloseHandle(h);
        if (err) *err = AppBranding::T(
            L"\u914D\u7F6E\u6587\u4EF6\u8FC7\u5927\uFF0C\u5DF2\u62D2\u7EDD\u8BFB\u53D6\u3002",
            L"Configuration file exceeds size limit.");
        return false;
    }
    out.resize(static_cast<size_t>(sz.QuadPart));
    size_t total = 0;
    while (total < out.size()) {
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(out.size() - total, 1 << 20));
        DWORD read = 0;
        if (!ReadFile(h, out.data() + total, chunk, &read, nullptr) || read == 0) break;
        total += read;
    }
    CloseHandle(h);
    out.resize(total);
    return true;
}

bool WriteAllFileBytes(const std::wstring& path, const std::string& data, std::wstring* err = nullptr) {
    DWORD existingAttr = GetFileAttributesW(path.c_str());
    if (existingAttr != INVALID_FILE_ATTRIBUTES && (existingAttr & FILE_ATTRIBUTE_REPARSE_POINT)) {
        if (err) *err = L"Refused to write through reparse point.";
        return false;
    }
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        if (err) *err = L"Cannot create or write file.";
        return false;
    }
    size_t total = 0;
    while (total < data.size()) {
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(data.size() - total, 1 << 20));
        DWORD written = 0;
        if (!WriteFile(h, data.data() + total, chunk, &written, nullptr) || written == 0) {
            CloseHandle(h);
            if (err) *err = L"WriteFile failed.";
            return false;
        }
        total += written;
    }
    CloseHandle(h);
    return true;
}

// ---------------- Minimal RFC-8259 JSON parser ----------------

struct JsonValue {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool boolVal = false;
    int64_t intVal = 0;
    std::string strVal;
    std::vector<JsonValue> arrVal;
    std::vector<std::pair<std::string, JsonValue>> objVal;

    const JsonValue* Find(std::string_view key) const {
        if (type != Object) return nullptr;
        for (const auto& kv : objVal) {
            if (kv.first == key) return &kv.second;
        }
        return nullptr;
    }
};

class JsonParser {
public:
    explicit JsonParser(std::string_view s) : s_(s) {
        if (s_.size() >= 3 && static_cast<uint8_t>(s_[0]) == 0xEF &&
            static_cast<uint8_t>(s_[1]) == 0xBB && static_cast<uint8_t>(s_[2]) == 0xBF) {
            pos_ = 3;
        }
    }

    bool Parse(JsonValue& out) {
        SkipWs();
        if (!ParseValue(out, 0)) return false;
        SkipWs();
        return pos_ == s_.size();
    }

private:
    static constexpr int kMaxDepth = 32;
    std::string_view s_;
    size_t pos_ = 0;

    void SkipWs() {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\r' || s_[pos_] == '\n')) {
            ++pos_;
        }
    }

    bool ParseValue(JsonValue& out, int depth) {
        if (depth > kMaxDepth) return false;
        SkipWs();
        if (pos_ >= s_.size()) return false;
        char c = s_[pos_];
        if (c == '{') return ParseObject(out, depth + 1);
        if (c == '[') return ParseArray(out, depth + 1);
        if (c == '"') {
            out.type = JsonValue::String;
            return ParseString(out.strVal);
        }
        if (c == 't' && s_.substr(pos_, 4) == "true") {
            pos_ += 4;
            out.type = JsonValue::Bool;
            out.boolVal = true;
            return true;
        }
        if (c == 'f' && s_.substr(pos_, 5) == "false") {
            pos_ += 5;
            out.type = JsonValue::Bool;
            out.boolVal = false;
            return true;
        }
        if (c == 'n' && s_.substr(pos_, 4) == "null") {
            pos_ += 4;
            out.type = JsonValue::Null;
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) return ParseNumber(out);
        return false;
    }

    bool ParseObject(JsonValue& out, int depth) {
        if (depth > kMaxDepth) return false;
        out.type = JsonValue::Object;
        ++pos_; // '{'
        SkipWs();
        if (pos_ < s_.size() && s_[pos_] == '}') { ++pos_; return true; }
        while (pos_ < s_.size()) {
            SkipWs();
            if (pos_ >= s_.size() || s_[pos_] != '"') return false;
            std::string key;
            if (!ParseString(key)) return false;
            SkipWs();
            if (pos_ >= s_.size() || s_[pos_] != ':') return false;
            ++pos_;
            JsonValue val;
            if (!ParseValue(val, depth)) return false;
            out.objVal.emplace_back(std::move(key), std::move(val));
            SkipWs();
            if (pos_ < s_.size() && s_[pos_] == ',') { ++pos_; continue; }
            if (pos_ < s_.size() && s_[pos_] == '}') { ++pos_; return true; }
            return false;
        }
        return false;
    }

    bool ParseArray(JsonValue& out, int depth) {
        if (depth > kMaxDepth) return false;
        out.type = JsonValue::Array;
        ++pos_; // '['
        SkipWs();
        if (pos_ < s_.size() && s_[pos_] == ']') { ++pos_; return true; }
        while (pos_ < s_.size()) {
            JsonValue val;
            if (!ParseValue(val, depth)) return false;
            out.arrVal.push_back(std::move(val));
            SkipWs();
            if (pos_ < s_.size() && s_[pos_] == ',') { ++pos_; continue; }
            if (pos_ < s_.size() && s_[pos_] == ']') { ++pos_; return true; }
            return false;
        }
        return false;
    }

    bool ParseHex4(uint32_t& code) {
        if (pos_ + 4 > s_.size()) return false;
        code = 0;
        for (int i = 0; i < 4; ++i) {
            char c = s_[pos_++];
            code <<= 4;
            if (c >= '0' && c <= '9') code |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') code |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') code |= static_cast<uint32_t>(c - 'A' + 10);
            else return false;
        }
        return true;
    }

    static void AppendUtf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool ParseString(std::string& out) {
        ++pos_; // '"'
        while (pos_ < s_.size()) {
            char c = s_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= s_.size()) return false;
                char e = s_[pos_++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t cp = 0;
                        if (!ParseHex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF && pos_ + 6 <= s_.size() &&
                            s_[pos_] == '\\' && s_[pos_ + 1] == 'u') {
                            pos_ += 2;
                            uint32_t low = 0;
                            if (!ParseHex4(low)) return false;
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                        }
                        AppendUtf8(out, cp);
                        break;
                    }
                    default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool ParseNumber(JsonValue& out) {
        out.type = JsonValue::Number;
        bool neg = false;
        if (s_[pos_] == '-') { neg = true; ++pos_; }
        if (pos_ >= s_.size() || s_[pos_] < '0' || s_[pos_] > '9') return false;
        uint64_t val = 0;
        constexpr uint64_t kMaxAbs = 9223372036854775807ULL;
        while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') {
            uint64_t d = static_cast<uint64_t>(s_[pos_] - '0');
            if (val <= (kMaxAbs - d) / 10ULL) {
                val = val * 10ULL + d;
            } else {
                val = kMaxAbs;
            }
            ++pos_;
        }
        if (pos_ < s_.size() && (s_[pos_] == '.' || s_[pos_] == 'e' || s_[pos_] == 'E')) {
            while (pos_ < s_.size() && (s_[pos_] == '.' || s_[pos_] == 'e' || s_[pos_] == 'E' ||
                                        s_[pos_] == '+' || s_[pos_] == '-' ||
                                        (s_[pos_] >= '0' && s_[pos_] <= '9'))) {
                ++pos_;
            }
        }
        out.intVal = neg ? -static_cast<int64_t>(val) : static_cast<int64_t>(val);
        return true;
    }
};

void AppendJsonString(std::string& out, std::wstring_view ws) {
    std::string u8 = WideToUtf8(ws);
    out.push_back('"');
    for (unsigned char c : u8) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    static constexpr char kHex[] = "0123456789abcdef";
                    char buf[7] = { '\\', 'u', '0', '0', kHex[(c >> 4) & 0xF], kHex[c & 0xF], '\0' };
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
}

void AppendIndent(std::string& out, int level) {
    for (int i = 0; i < level; ++i) out += "  ";
}

HotkeyBinding ParseJsonHotkey(const JsonValue* v) {
    HotkeyBinding hk;
    if (!v || v->type != JsonValue::Object) return hk;
    if (const auto* m = v->Find("Modifiers"); m && m->type == JsonValue::Number)
        hk.modifiers = static_cast<uint32_t>(m->intVal);
    if (const auto* k = v->Find("VirtualKey"); k && k->type == JsonValue::Number)
        hk.virtualKey = static_cast<uint32_t>(k->intVal);
    return hk;
}

std::wstring GetJsonWStr(const JsonValue& obj, std::string_view key) {
    if (const auto* v = obj.Find(key); v && v->type == JsonValue::String) {
        return Utf8ToWide(v->strVal);
    }
    return {};
}

bool GetJsonBool(const JsonValue& obj, std::string_view key, bool defVal) {
    if (const auto* v = obj.Find(key); v && v->type == JsonValue::Bool) return v->boolVal;
    return defVal;
}

int GetJsonInt(const JsonValue& obj, std::string_view key, int defVal) {
    if (const auto* v = obj.Find(key); v && v->type == JsonValue::Number) return static_cast<int>(v->intVal);
    return defVal;
}

// ---------------- YAML helpers ----------------

std::wstring YamlScalar(std::wstring_view value) {
    if (value.empty()) return L"\"\"";
    bool needsQuotes = false;
    if (IsWideSpace(value.front()) || IsWideSpace(value.back())) {
        needsQuotes = true;
    } else if (value == L"true" || value == L"false" || value == L"null" || value == L"~") {
        needsQuotes = true;
    } else {
        for (wchar_t c : value) {
            if (c == L':' || c == L'#' || c == L'"' || c == L'\'' || c == L'\\' ||
                c == L'\r' || c == L'\n' || c == L'\t' ||
                c == L'[' || c == L']' || c == L'{' || c == L'}' ||
                c == L',' || c == L'&' || c == L'*' || c == L'!' ||
                c == L'|' || c == L'>' || c == L'%' || c == L'@' || c == L'`') {
                needsQuotes = true;
                break;
            }
        }
    }
    if (!needsQuotes) return std::wstring(value);

    std::wstring sb;
    sb.reserve(value.size() + 8);
    sb.push_back(L'"');
    for (wchar_t c : value) {
        if (c == L'\\') sb += L"\\\\";
        else if (c == L'"') sb += L"\\\"";
        else if (c == L'\r') sb += L"\\r";
        else if (c == L'\n') sb += L"\\n";
        else if (c == L'\t') sb += L"\\t";
        else sb.push_back(c);
    }
    sb.push_back(L'"');
    return sb;
}

std::wstring_view UnquoteYamlScalarView(std::wstring_view raw, std::vector<std::wstring>& arena) {
    if (raw.empty()) return {};
    if (raw.size() >= 2 && raw.front() == L'"' && raw.back() == L'"') {
        std::wstring_view inner = raw.substr(1, raw.size() - 2);
        if (inner.find(L'\\') == std::wstring_view::npos) return inner;
        std::wstring sb;
        sb.reserve(inner.size());
        for (size_t i = 0; i < inner.size(); ++i) {
            wchar_t c = inner[i];
            if (c == L'\\' && i + 1 < inner.size()) {
                wchar_t next = inner[++i];
                if (next == L'n') sb.push_back(L'\n');
                else if (next == L'r') sb.push_back(L'\r');
                else if (next == L't') sb.push_back(L'\t');
                else if (next == L'\\') sb.push_back(L'\\');
                else if (next == L'"') sb.push_back(L'"');
                else sb.push_back(next);
            } else {
                sb.push_back(c);
            }
        }
        arena.push_back(std::move(sb));
        return arena.back();
    }
    if (raw.size() >= 2 && raw.front() == L'\'' && raw.back() == L'\'') {
        std::wstring_view inner = raw.substr(1, raw.size() - 2);
        if (inner.find(L"''") == std::wstring_view::npos) return inner;
        std::wstring sb;
        sb.reserve(inner.size());
        for (size_t i = 0; i < inner.size(); ++i) {
            if (inner[i] == L'\'' && i + 1 < inner.size() && inner[i + 1] == L'\'') {
                sb.push_back(L'\'');
                ++i;
            } else {
                sb.push_back(inner[i]);
            }
        }
        arena.push_back(std::move(sb));
        return arena.back();
    }
    size_t hashIdx = raw.find(L" #");
    if (hashIdx != std::wstring_view::npos) {
        raw = TrimWideView(raw.substr(0, hashIdx));
    }
    return raw;
}

bool SplitYamlKeyValue(std::wstring_view line, std::wstring_view& key, std::wstring_view& val, std::vector<std::wstring>& arena) {
    size_t colon = line.find(L':');
    if (colon == std::wstring_view::npos || colon == 0) return false;
    key = TrimWideView(line.substr(0, colon));
    size_t start = colon + 1;
    while (start < line.size() && IsWideSpace(line[start])) ++start;
    val = UnquoteYamlScalarView(line.substr(start), arena);
    return true;
}

bool TryParseBool(std::wstring_view text, bool& out) {
    if (EqualsIgnoreCase(text, L"true")) { out = true; return true; }
    if (EqualsIgnoreCase(text, L"false")) { out = false; return true; }
    return false;
}

std::wstring_view StripPwaSuffix(std::wstring_view name) {
    std::wstring_view s = TrimWideView(name);
    if (s.size() > 4 && EndsWithIgnoreCase(s, L" PWA")) {
        return TrimWideView(s.substr(0, s.size() - 4));
    }
    if (s.size() > 3 && EndsWithIgnoreCase(s, L"PWA")) {
        return TrimWideView(s.substr(0, s.size() - 3));
    }
    return s;
}

struct YamlItem {
    std::wstring_view actionId, name, kind, hotkey, target, enabled;
    void Set(std::wstring_view k, std::wstring_view v) {
        if (EqualsIgnoreCase(k, L"action_id")) actionId = v;
        else if (EqualsIgnoreCase(k, L"name")) name = v;
        else if (EqualsIgnoreCase(k, L"kind")) kind = v;
        else if (EqualsIgnoreCase(k, L"hotkey")) hotkey = v;
        else if (EqualsIgnoreCase(k, L"target")) target = v;
        else if (EqualsIgnoreCase(k, L"enabled")) enabled = v;
    }
};

struct ParsedYamlDoc {
    std::optional<bool> showVolumeOsd;
    std::optional<bool> startMinimizedToTray;
    std::optional<bool> startWithWindows;
    bool hasCustomSection = false;
    std::vector<std::wstring> arena;
    std::vector<YamlItem> builtInActions;
    std::vector<YamlItem> customHotkeys;
};

ParsedYamlDoc ParseYamlText(std::wstring_view text) {
    ParsedYamlDoc doc;
    doc.arena.reserve(32);
    doc.builtInActions.reserve(8);
    doc.customHotkeys.reserve(32);
    int section = 0; // 0=none, 1=built_in, 2=custom
    YamlItem* currentItem = nullptr;

    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find(L'\n', pos);
        std::wstring_view raw = (nl == std::wstring_view::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        if (!raw.empty() && raw.back() == L'\r') raw.remove_suffix(1);
        pos = (nl == std::wstring_view::npos) ? text.size() + 1 : nl + 1;

        size_t indent = 0;
        while (indent < raw.size() && raw[indent] == L' ') ++indent;
        std::wstring_view trimmed = TrimWideView(raw);
        if (trimmed.empty() || trimmed[0] == L'#') continue;

        if (StartsWithIgnoreCase(trimmed, L"custom_hotkeys:")) {
            doc.hasCustomSection = true;
        }

        if (indent == 0 && trimmed[0] != L'-') {
            currentItem = nullptr;
            std::wstring_view key, val;
            if (!SplitYamlKeyValue(trimmed, key, val, doc.arena)) continue;

            if (key == L"show_volume_osd") {
                bool b = false; if (TryParseBool(val, b)) doc.showVolumeOsd = b;
                section = 0;
            } else if (key == L"start_minimized_to_tray") {
                bool b = false; if (TryParseBool(val, b)) doc.startMinimizedToTray = b;
                section = 0;
            } else if (key == L"start_with_windows") {
                bool b = false; if (TryParseBool(val, b)) doc.startWithWindows = b;
                section = 0;
            } else if (key == L"built_in_actions") {
                section = 1;
            } else if (key == L"custom_hotkeys") {
                section = 2;
            } else {
                section = 0;
            }
            continue;
        }

        if (section == 0 || trimmed == L"[]") continue;

        if (trimmed.size() >= 2 && trimmed[0] == L'-' && trimmed[1] == L' ') {
            if (section == 1) {
                doc.builtInActions.emplace_back();
                currentItem = &doc.builtInActions.back();
            } else {
                doc.customHotkeys.emplace_back();
                currentItem = &doc.customHotkeys.back();
            }
            trimmed = TrimWideView(trimmed.substr(2));
        }

        if (currentItem) {
            std::wstring_view k, v;
            if (SplitYamlKeyValue(trimmed, k, v, doc.arena)) {
                currentItem->Set(k, v);
            }
        }
    }
    return doc;
}

class AppNameIndex {
public:
    explicit AppNameIndex(const std::vector<DiscoverableApp>& apps) {
        exact_.reserve(apps.size() * 2 + 1);
        normalized_.reserve(apps.size() * 2 + 1);
        for (const auto& app : apps) {
            if (app.name.empty()) continue;
            Index(exact_, app.name, &app);
            Index(normalized_, StripPwaSuffix(app.name), &app);
        }
    }

    const DiscoverableApp* Find(std::wstring_view name, std::wstring_view kindLabel) const {
        const Matches* m = nullptr;
        auto it = exact_.find(name);
        if (it != exact_.end()) {
            m = &it->second;
        } else {
            auto it2 = normalized_.find(StripPwaSuffix(name));
            if (it2 != normalized_.end()) m = &it2->second;
        }
        if (!m) return nullptr;

        bool preferPwa = EqualsIgnoreCase(kindLabel, L"PWA") ||
                         EqualsIgnoreCase(kindLabel, TargetKinds::EdgePwa) ||
                         EqualsIgnoreCase(kindLabel, TargetKinds::ChromePwa);
        return (preferPwa && m->firstPwa) ? m->firstPwa : m->first;
    }

private:
    struct Matches {
        const DiscoverableApp* first = nullptr;
        const DiscoverableApp* firstPwa = nullptr;
    };
    using Map = std::unordered_map<std::wstring_view, Matches, CaseInsensitiveHash, CaseInsensitiveEqual>;
    Map exact_;
    Map normalized_;

    static void Index(Map& map, std::wstring_view key, const DiscoverableApp* app) {
        auto& m = map[key];
        if (!m.first) m.first = app;
        if (!m.firstPwa && (app->kind == TargetKinds::EdgePwa || app->kind == TargetKinds::ChromePwa)) {
            m.firstPwa = app;
        }
    }
};

} // namespace

std::wstring ConfigService::ConfigFilePath() {
    if (IsPackagedApp()) {
        PWSTR localAppData = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(guids::kFOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData) {
            std::wstring res = CombinePath(CombinePath(localAppData, L"KeyVoke"), L"config.json");
            CoTaskMemFree(localAppData);
            return res;
        }
    }
    return CombinePath(GetDirectoryName(GetExePath()), L"config.json");
}

AppConfig ConfigService::Load() {
    std::wstring path = ConfigFilePath();
    if (!FileExists(path)) {
        AppConfig defaults = AppConfig::CreateDefault();
        Save(defaults);
        return defaults;
    }

    std::string bytes;
    constexpr uint64_t kMaxConfigBytes = 4ULL * 1024 * 1024;
    if (ReadAllFileBytes(path, bytes, kMaxConfigBytes)) {
        JsonValue root;
        JsonParser parser(bytes);
        if (parser.Parse(root) && root.type == JsonValue::Object) {
            AppConfig cfg;
            cfg.showVolumeOsd = GetJsonBool(root, "ShowVolumeOsd", true);
            cfg.startMinimizedToTray = GetJsonBool(root, "StartMinimizedToTray", false);
            cfg.customSortBy = GetJsonWStr(root, "CustomSortBy");
            cfg.customSortDescending = GetJsonBool(root, "CustomSortDescending", false);

            if (const auto* arr = root.Find("BuiltInActions"); arr && arr->type == JsonValue::Array) {
                for (const auto& item : arr->arrVal) {
                    if (item.type != JsonValue::Object) continue;
                    BuiltInActionConfig act;
                    act.actionId = GetJsonWStr(item, "ActionId");
                    act.enabled = GetJsonBool(item, "Enabled", true);
                    act.hotkey = ParseJsonHotkey(item.Find("Hotkey"));
                    if (!act.actionId.empty()) cfg.builtInActions.push_back(std::move(act));
                }
            }

            if (const auto* arr = root.Find("CustomHotkeys"); arr && arr->type == JsonValue::Array) {
                for (const auto& item : arr->arrVal) {
                    if (item.type != JsonValue::Object) continue;
                    CustomHotkeyEntry entry;
                    entry.id = GetJsonWStr(item, "Id");
                    entry.name = GetJsonWStr(item, "Name");
                    entry.kind = GetJsonWStr(item, "Kind");
                    if (entry.kind.empty()) entry.kind = TargetKinds::StartMenu;
                    entry.target = GetJsonWStr(item, "Target");
                    entry.arguments = GetJsonWStr(item, "Arguments");
                    entry.workingDirectory = GetJsonWStr(item, "WorkingDirectory");
                    entry.appUserModelId = GetJsonWStr(item, "AppUserModelId");
                    entry.executablePath = GetJsonWStr(item, "ExecutablePath");
                    entry.iconPath = GetJsonWStr(item, "IconPath");
                    entry.iconIndex = GetJsonInt(item, "IconIndex", 0);
                    entry.enabled = GetJsonBool(item, "Enabled", true);
                    entry.hotkey = ParseJsonHotkey(item.Find("Hotkey"));
                    cfg.customHotkeys.push_back(std::move(entry));
                }
            }

            cfg.EnsureBuiltInDefaults();
            return cfg;
        }
    }

    // Corrupt config: back up and return defaults
    CopyFileW(path.c_str(), (path + L".bak").c_str(), FALSE);
    return AppConfig::CreateDefault();
}

bool ConfigService::Save(AppConfig& config, std::wstring* errorMessage) {
    config.EnsureBuiltInDefaults();
    std::wstring path = ConfigFilePath();
    std::wstring dir = GetDirectoryName(path);
    if (!dir.empty() && !DirectoryExists(dir)) {
        SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    }

    std::string out;
    out.reserve(4096);
    out += "{\r\n";
    AppendIndent(out, 1); out += "\"ShowVolumeOsd\": "; out += config.showVolumeOsd ? "true" : "false"; out += ",\r\n";

    AppendIndent(out, 1); out += "\"BuiltInActions\": [";
    if (!config.builtInActions.empty()) {
        out += "\r\n";
        for (size_t i = 0; i < config.builtInActions.size(); ++i) {
            const auto& act = config.builtInActions[i];
            AppendIndent(out, 2); out += "{\r\n";
            AppendIndent(out, 3); out += "\"ActionId\": "; AppendJsonString(out, act.actionId); out += ",\r\n";
            AppendIndent(out, 3); out += "\"Enabled\": "; out += act.enabled ? "true" : "false"; out += ",\r\n";
            AppendIndent(out, 3); out += "\"Hotkey\": {\r\n";
            AppendIndent(out, 4); out += "\"Modifiers\": " + UIntToStr(act.hotkey.modifiers) + ",\r\n";
            AppendIndent(out, 4); out += "\"VirtualKey\": " + UIntToStr(act.hotkey.virtualKey) + "\r\n";
            AppendIndent(out, 3); out += "}\r\n";
            AppendIndent(out, 2); out += (i + 1 < config.builtInActions.size()) ? "},\r\n" : "}\r\n";
        }
        AppendIndent(out, 1);
    }
    out += "],\r\n";

    AppendIndent(out, 1); out += "\"CustomHotkeys\": [";
    if (!config.customHotkeys.empty()) {
        out += "\r\n";
        for (size_t i = 0; i < config.customHotkeys.size(); ++i) {
            const auto& e = config.customHotkeys[i];
            AppendIndent(out, 2); out += "{\r\n";
            AppendIndent(out, 3); out += "\"Id\": "; AppendJsonString(out, e.id); out += ",\r\n";
            AppendIndent(out, 3); out += "\"Name\": "; AppendJsonString(out, e.name); out += ",\r\n";
            AppendIndent(out, 3); out += "\"Kind\": "; AppendJsonString(out, e.kind); out += ",\r\n";
            AppendIndent(out, 3); out += "\"Target\": "; AppendJsonString(out, e.target); out += ",\r\n";
            AppendIndent(out, 3); out += "\"Arguments\": "; AppendJsonString(out, e.arguments); out += ",\r\n";
            AppendIndent(out, 3); out += "\"WorkingDirectory\": "; AppendJsonString(out, e.workingDirectory); out += ",\r\n";
            AppendIndent(out, 3); out += "\"AppUserModelId\": "; AppendJsonString(out, e.appUserModelId); out += ",\r\n";
            AppendIndent(out, 3); out += "\"ExecutablePath\": "; AppendJsonString(out, e.executablePath); out += ",\r\n";
            AppendIndent(out, 3); out += "\"IconPath\": "; AppendJsonString(out, e.iconPath); out += ",\r\n";
            AppendIndent(out, 3); out += "\"IconIndex\": " + IntToStr(e.iconIndex) + ",\r\n";
            AppendIndent(out, 3); out += "\"Enabled\": "; out += e.enabled ? "true" : "false"; out += ",\r\n";
            AppendIndent(out, 3); out += "\"Hotkey\": {\r\n";
            AppendIndent(out, 4); out += "\"Modifiers\": " + UIntToStr(e.hotkey.modifiers) + ",\r\n";
            AppendIndent(out, 4); out += "\"VirtualKey\": " + UIntToStr(e.hotkey.virtualKey) + "\r\n";
            AppendIndent(out, 3); out += "}\r\n";
            AppendIndent(out, 2); out += (i + 1 < config.customHotkeys.size()) ? "},\r\n" : "}\r\n";
        }
        AppendIndent(out, 1);
    }
    out += "],\r\n";

    AppendIndent(out, 1); out += "\"StartMinimizedToTray\": "; out += config.startMinimizedToTray ? "true" : "false"; out += ",\r\n";
    AppendIndent(out, 1); out += "\"CustomSortBy\": "; AppendJsonString(out, config.customSortBy); out += ",\r\n";
    AppendIndent(out, 1); out += "\"CustomSortDescending\": "; out += config.customSortDescending ? "true" : "false"; out += "\r\n";
    out += "}";

    std::wstring tmp = path + L".tmp";
    if (!WriteAllFileBytes(tmp, out, errorMessage)) {
        DeleteFileW(tmp.c_str());
        return false;
    }

    if (FileExists(path)) {
        if (!ReplaceFileW(path.c_str(), tmp.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr)) {
            if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                if (errorMessage) *errorMessage = L"Failed to replace config.json.";
                DeleteFileW(tmp.c_str());
                return false;
            }
        }
    } else {
        if (!MoveFileW(tmp.c_str(), path.c_str())) {
            if (errorMessage) *errorMessage = L"Failed to move temp file to config.json.";
            DeleteFileW(tmp.c_str());
            return false;
        }
    }
    return true;
}

std::wstring ConfigService::ExportToYamlString(AppConfig& config, bool startWithWindows) {
    config.EnsureBuiltInDefaults();
    std::wstring sb;
    sb.reserve(2048);
    sb += L"# \u70ED\u952E\u5B9D (KeyVoke) \u914D\u7F6E\u6587\u4EF6\r\n";
    sb += L"show_volume_osd: "; sb += config.showVolumeOsd ? L"true\r\n" : L"false\r\n";
    sb += L"start_minimized_to_tray: "; sb += config.startMinimizedToTray ? L"true\r\n" : L"false\r\n";
    sb += L"start_with_windows: "; sb += startWithWindows ? L"true\r\n" : L"false\r\n";
    sb += L"\r\n";

    sb += L"built_in_actions:\r\n";
    for (const auto& act : config.builtInActions) {
        sb += L"  - action_id: " + YamlScalar(act.actionId) + L"\r\n";
        sb += L"    title: " + YamlScalar(AppConfig::GetBuiltInTitle(act.actionId)) + L"\r\n";
        sb += L"    enabled: "; sb += act.enabled ? L"true\r\n" : L"false\r\n";
        sb += L"    hotkey: " + YamlScalar(act.hotkey.DisplayText()) + L"\r\n";
    }

    sb += L"\r\n";
    if (config.customHotkeys.empty()) {
        sb += L"custom_hotkeys: []\r\n";
    } else {
        sb += L"custom_hotkeys:\r\n";
        for (const auto& e : config.customHotkeys) {
            sb += L"  - name: " + YamlScalar(e.name) + L"\r\n";
            sb += L"    kind: " + YamlScalar(TargetKinds::GetDisplayLabel(e.kind)) + L"\r\n";
            sb += L"    enabled: "; sb += e.enabled ? L"true\r\n" : L"false\r\n";
            sb += L"    hotkey: " + YamlScalar(e.hotkey.DisplayText()) + L"\r\n";
            if (e.kind == TargetKinds::File && !e.target.empty()) {
                sb += L"    target: " + YamlScalar(e.target) + L"\r\n";
            }
        }
    }
    return sb;
}

bool ConfigService::ExportToYamlFile(AppConfig& config, bool startWithWindows, const std::wstring& filePath, std::wstring* errorMessage) {
    std::wstring yaml = ExportToYamlString(config, startWithWindows);
    return WriteAllFileBytes(filePath, WideToUtf8(yaml), errorMessage);
}

bool ConfigService::ImportFromYamlFile(const std::wstring& filePath,
                                       AppConfig& targetConfig,
                                       const std::vector<DiscoverableApp>& discoveredApps,
                                       YamlImportSummary& outSummary,
                                       std::wstring* errorMessage) {
    outSummary = {};
    if (!FileExists(filePath)) {
        if (errorMessage) *errorMessage = AppBranding::T(
            L"\u627E\u4E0D\u5230\u6307\u5B9A\u7684 YAML \u914D\u7F6E\u6587\u4EF6\u3002",
            L"YAML file not found.");
        return false;
    }

    std::string rawBytes;
    constexpr uint64_t kMaxYamlBytes = 2ULL * 1024 * 1024;
    if (!ReadAllFileBytes(filePath, rawBytes, kMaxYamlBytes, errorMessage)) {
        return false;
    }

    // Strip UTF-8 BOM if present
    std::string_view sv(rawBytes);
    if (sv.size() >= 3 && static_cast<uint8_t>(sv[0]) == 0xEF &&
        static_cast<uint8_t>(sv[1]) == 0xBB && static_cast<uint8_t>(sv[2]) == 0xBF) {
        sv.remove_prefix(3);
    }

    std::wstring wideText = Utf8ToWide(sv);
    ParsedYamlDoc doc = ParseYamlText(wideText);

    targetConfig.EnsureBuiltInDefaults();
    if (doc.showVolumeOsd.has_value()) targetConfig.showVolumeOsd = *doc.showVolumeOsd;
    if (doc.startMinimizedToTray.has_value()) targetConfig.startMinimizedToTray = *doc.startMinimizedToTray;
    outSummary.startWithWindows = doc.startWithWindows;

    // 1. Apply built-in actions
    for (const auto& item : doc.builtInActions) {
        if (item.actionId.empty()) continue;
        for (auto& act : targetConfig.builtInActions) {
            if (EqualsIgnoreCase(act.actionId, item.actionId)) {
                bool enabledVal = false;
                if (TryParseBool(item.enabled, enabledVal)) act.enabled = enabledVal;
                HotkeyBinding hk;
                if (HotkeyBinding::TryParse(item.hotkey, hk)) act.hotkey = hk;
                ++outSummary.builtInUpdated;
                break;
            }
        }
    }

    // 2. Custom hotkeys
    std::unordered_map<std::wstring_view, const CustomHotkeyEntry*, CaseInsensitiveHash, CaseInsensitiveEqual> existingByName;
    existingByName.reserve(targetConfig.customHotkeys.size() * 2 + 1);
    for (const auto& c : targetConfig.customHotkeys) {
        if (!c.name.empty() && existingByName.find(c.name) == existingByName.end()) {
            existingByName.emplace(c.name, &c);
        }
    }

    if (!doc.customHotkeys.empty() || doc.hasCustomSection) {
        std::vector<CustomHotkeyEntry> imported;
        imported.reserve(doc.customHotkeys.size());
        std::optional<AppNameIndex> index;

        for (const auto& item : doc.customHotkeys) {
            if (TrimWideView(item.name).empty()) continue;

            HotkeyBinding binding;
            HotkeyBinding::TryParse(item.hotkey, binding);

            bool enabled = true;
            bool parsedEnabled = false;
            if (TryParseBool(item.enabled, parsedEnabled)) enabled = parsedEnabled;

            bool isFile = EqualsIgnoreCase(item.kind, L"\u6587\u4EF6") ||
                          EqualsIgnoreCase(item.kind, TargetKinds::File);

            if (isFile) {
                if (item.target.empty()) {
                    outSummary.unmatchedApps.push_back(std::wstring(item.name) + L" (\u7F3A\u5C11\u6587\u4EF6\u8DEF\u5F84)");
                    continue;
                }
                if (!IsSafeLocalFilePath(item.target)) {
                    outSummary.unmatchedApps.push_back(std::wstring(item.name) + L" (\u5DF2\u62E6\u622A\u975E\u672C\u5730\u5B89\u5168\u8DEF\u5F84)");
                    continue;
                }
                std::wstring targetStr(item.target);
                CustomHotkeyEntry e;
                e.id = CustomHotkeyEntry::GenerateId();
                e.name = std::wstring(item.name);
                e.kind = TargetKinds::File;
                e.target = targetStr;
                e.workingDirectory = FileExists(targetStr) ? GetDirectoryName(targetStr) : L"";
                e.executablePath = EndsWithIgnoreCase(targetStr, L".exe") ? targetStr : L"";
                e.iconPath = std::move(targetStr);
                e.enabled = enabled;
                e.hotkey = binding;
                outSummary.importedFiles.push_back(e.target);
                imported.push_back(std::move(e));
                ++outSummary.customMatched;
                continue;
            }

            if (!index.has_value()) index.emplace(discoveredApps);
            const DiscoverableApp* matched = index->Find(item.name, item.kind);
            if (matched) {
                CustomHotkeyEntry e;
                e.id = CustomHotkeyEntry::GenerateId();
                e.name = std::wstring(item.name);
                e.kind = matched->kind;
                e.target = matched->target;
                e.arguments = matched->arguments;
                e.workingDirectory = matched->workingDirectory;
                e.appUserModelId = matched->appUserModelId;
                e.executablePath = matched->executablePath;
                e.iconPath = matched->iconPath;
                e.iconIndex = matched->iconIndex;
                e.enabled = enabled;
                e.hotkey = binding;
                imported.push_back(std::move(e));
                ++outSummary.customMatched;
            } else {
                auto it = existingByName.find(item.name);
                if (it != existingByName.end() && !it->second->target.empty()) {
                    CustomHotkeyEntry reused = *it->second;
                    reused.enabled = enabled;
                    reused.hotkey = binding;
                    imported.push_back(std::move(reused));
                    ++outSummary.customMatched;
                } else {
                    outSummary.unmatchedApps.push_back(std::wstring(item.name));
                }
            }
        }

        targetConfig.customHotkeys = std::move(imported);
    }

    return true;
}

} // namespace keyvoke
