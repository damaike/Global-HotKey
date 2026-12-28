#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace keyvoke {

struct SearchQuery {
    std::wstring text;
    std::vector<uint64_t> initialMasks; // 0 means non-alphanumeric query char (can't match mask)
    bool hasInvalidInitialChar = false;

    explicit SearchQuery(std::wstring_view rawQuery);
};

class PinyinMatcher {
public:
    static uint64_t GetCharInitialMask(wchar_t ch);
    static void BuildSearchTokens(std::wstring_view text, std::vector<uint64_t>& outTokens);
    static std::vector<uint64_t> BuildSearchTokens(std::wstring_view text);
    static int MatchScore(std::wstring_view name,
                          const std::vector<uint64_t>& tokens,
                          std::wstring_view subtitle,
                          const SearchQuery& search);
    static int MatchScore(std::wstring_view name,
                          const std::vector<uint64_t>& tokens,
                          std::wstring_view subtitle,
                          std::wstring_view rawQuery);
};

} // namespace keyvoke
