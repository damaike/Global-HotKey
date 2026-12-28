#pragma once

#include <string>
#include <string_view>

namespace keyvoke {

class AppBranding {
public:
    static void SetLanguageOverride(std::wstring_view lang);
    static bool IsSimplifiedChinese();
    static const wchar_t* DisplayName();
    static const wchar_t* T(const wchar_t* zh, const wchar_t* en);
};

} // namespace keyvoke
