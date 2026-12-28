#include "branding.h"
#include "common.h"

namespace keyvoke {

namespace {
int g_langOverride = -1; // -1 = auto, 0 = en, 1 = zh
int g_detectedZh = -1;
} // namespace

void AppBranding::SetLanguageOverride(std::wstring_view lang) {
    if (lang.empty()) return;
    if (StartsWithIgnoreCase(lang, L"zh")) {
        g_langOverride = 1;
    } else if (StartsWithIgnoreCase(lang, L"en")) {
        g_langOverride = 0;
    }
}

bool AppBranding::IsSimplifiedChinese() {
    if (g_langOverride >= 0) return g_langOverride != 0;
    if (g_detectedZh < 0) {
        wchar_t localeName[LOCALE_NAME_MAX_LENGTH] = {};
        bool isZh = false;
        if (GetUserDefaultLocaleName(localeName, LOCALE_NAME_MAX_LENGTH) > 0) {
            std::wstring_view loc(localeName);
            isZh = StartsWithIgnoreCase(loc, L"zh-CN") ||
                   StartsWithIgnoreCase(loc, L"zh-SG") ||
                   StartsWithIgnoreCase(loc, L"zh-Hans");
        }
        // Also check UI language (primary user preference on Windows)
        LANGID uiLang = GetUserDefaultUILanguage();
        if (PRIMARYLANGID(uiLang) == LANG_CHINESE) {
            WORD sub = SUBLANGID(uiLang);
            if (sub == SUBLANG_CHINESE_SIMPLIFIED || sub == SUBLANG_CHINESE_SINGAPORE) {
                isZh = true;
            } else {
                isZh = false;
            }
        } else if (uiLang != 0) {
            isZh = false;
        }
        g_detectedZh = isZh ? 1 : 0;
    }
    return g_detectedZh != 0;
}

const wchar_t* AppBranding::DisplayName() {
    return IsSimplifiedChinese() ? L"\u70ED\u952E\u5B9D" : L"KeyVoke";
}

const wchar_t* AppBranding::T(const wchar_t* zh, const wchar_t* en) {
    return IsSimplifiedChinese() ? zh : en;
}

} // namespace keyvoke
