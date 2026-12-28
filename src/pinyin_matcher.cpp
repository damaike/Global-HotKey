#include "pinyin_matcher.h"
#include "pinyin_table.h"
#include "common.h"

namespace keyvoke {

namespace {

constexpr uint64_t BitForChar(wchar_t c) {
    if (c >= L'A' && c <= L'Z') return 1ULL << (c - L'A');
    if (c >= L'a' && c <= L'z') return 1ULL << (c - L'a');
    if (c >= L'0' && c <= L'9') return 1ULL << (26 + (c - L'0'));
    return 0ULL;
}

constexpr uint64_t MaskFromStr(const char* s) {
    uint64_t m = 0;
    for (int i = 0; s[i] != '\0'; ++i) {
        m |= BitForChar(static_cast<wchar_t>(s[i]));
    }
    return m;
}

struct PolyEntry {
    wchar_t ch;
    uint64_t mask;
};

// Exact polyphonic Chinese characters table matching C# PinyinMatcher.cs
static constexpr PolyEntry kPolyphonic[] = {
    { L'\u963F', MaskFromStr("AE") },  // 阿
    { L'\u827E', MaskFromStr("AY") },  // 艾
    { L'\u71AC', MaskFromStr("A") },   // 熬
    { L'\u6252', MaskFromStr("BP") },  // 扒
    { L'\u5821', MaskFromStr("BP") },  // 堡
    { L'\u66B4', MaskFromStr("BP") },  // 暴
    { L'\u6241', MaskFromStr("BP") },  // 扁
    { L'\u4FBF', MaskFromStr("BP") },  // 便
    { L'\u6CCA', MaskFromStr("BP") },  // 泊
    { L'\u8180', MaskFromStr("BP") },  // 膀
    { L'\u8F9F', MaskFromStr("BP") },  // 辟
    { L'\u5C4F', MaskFromStr("BP") },  // 屏
    { L'\u7011', MaskFromStr("BP") },  // 瀑
    { L'\u79D8', MaskFromStr("BM") },  // 秘
    { L'\u6CCC', MaskFromStr("BM") },  // 泌
    { L'\u4F5B', MaskFromStr("BF") },  // 佛
    { L'\u53C2', MaskFromStr("CS") },  // 参
    { L'\u85CF', MaskFromStr("CZ") },  // 藏
    { L'\u66FE', MaskFromStr("CZ") },  // 曾
    { L'\u67E5', MaskFromStr("CZ") },  // 查
    { L'\u5239', MaskFromStr("CS") },  // 刹
    { L'\u7985', MaskFromStr("CS") },  // 禅
    { L'\u98A4', MaskFromStr("CZ") },  // 颤
    { L'\u5382', MaskFromStr("CA") },  // 厂
    { L'\u957F', MaskFromStr("CZ") },  // 长
    { L'\u671D', MaskFromStr("CZ") },  // 朝
    { L'\u8F66', MaskFromStr("CJ") },  // 车
    { L'\u79F0', MaskFromStr("CT") },  // 称
    { L'\u6F84', MaskFromStr("CD") },  // 澄
    { L'\u4E58', MaskFromStr("CS") },  // 乘
    { L'\u5319', MaskFromStr("CS") },  // 匙
    { L'\u91CD', MaskFromStr("CZ") },  // 重
    { L'\u4EC7', MaskFromStr("CQ") },  // 仇
    { L'\u81ED', MaskFromStr("CX") },  // 臭
    { L'\u755C', MaskFromStr("CX") },  // 畜
    { L'\u4F20', MaskFromStr("CZ") },  // 传
    { L'\u5E62', MaskFromStr("CZ") },  // 幢
    { L'\u4F3A', MaskFromStr("CS") },  // 伺
    { L'\u6512', MaskFromStr("CZ") },  // 攒
    { L'\u64AE', MaskFromStr("CZ") },  // 撮
    { L'\u5355', MaskFromStr("DSC") }, // 单
    { L'\u5927', MaskFromStr("DT") },  // 大
    { L'\u5446', MaskFromStr("DA") },  // 呆
    { L'\u5F39', MaskFromStr("DT") },  // 弹
    { L'\u5F53', MaskFromStr("DT") },  // 当
    { L'\u5F97', MaskFromStr("DT") },  // 得
    { L'\u7684', MaskFromStr("DT") },  // 的
    { L'\u5730', MaskFromStr("DT") },  // 地
    { L'\u8C03', MaskFromStr("DT") },  // 调
    { L'\u4E01', MaskFromStr("DZ") },  // 丁
    { L'\u90FD', MaskFromStr("DT") },  // 都
    { L'\u8BFB', MaskFromStr("DT") },  // 读
    { L'\u63D0', MaskFromStr("DT") },  // 提
    { L'\u77F3', MaskFromStr("DS") },  // 石
    { L'\u6076', MaskFromStr("EW") },  // 恶
    { L'\u54E6', MaskFromStr("EO") },  // 哦
    { L'\u756A', MaskFromStr("FP") },  // 番
    { L'\u812F', MaskFromStr("FP") },  // 脯
    { L'\u7ED9', MaskFromStr("GJ") },  // 给
    { L'\u5E7F', MaskFromStr("GA") },  // 广
    { L'\u9F9F', MaskFromStr("GJQ") }, // 龟
    { L'\u67DC', MaskFromStr("GJ") },  // 柜
    { L'\u5408', MaskFromStr("GH") },  // 合
    { L'\u7EA2', MaskFromStr("GH") },  // 红
    { L'\u5939', MaskFromStr("GJ") },  // 夹
    { L'\u8D3E', MaskFromStr("GJ") },  // 贾
    { L'\u9888', MaskFromStr("GJ") },  // 颈
    { L'\u53E5', MaskFromStr("GJ") },  // 句
    { L'\u82A5', MaskFromStr("GJ") },  // 芥
    { L'\u625B', MaskFromStr("GK") },  // 扛
    { L'\u62EC', MaskFromStr("GK") },  // 括
    { L'\u8FD8', MaskFromStr("HX") },  // 还
    { L'\u884C', MaskFromStr("HX") },  // 行
    { L'\u5DF7', MaskFromStr("HX") },  // 巷
    { L'\u5413', MaskFromStr("HX") },  // 吓
    { L'\u4F1A', MaskFromStr("HK") },  // 会
    { L'\u54B3', MaskFromStr("HK") },  // 咳
    { L'\u542D', MaskFromStr("HK") },  // 吭
    { L'\u5947', MaskFromStr("JQ") },  // 奇
    { L'\u9F50', MaskFromStr("JQ") },  // 齐
    { L'\u671F', MaskFromStr("JQ") },  // 期
    { L'\u5F3A', MaskFromStr("JQ") },  // 强
    { L'\u5708', MaskFromStr("JQ") },  // 圈
    { L'\u7A3D', MaskFromStr("JQ") },  // 稽
    { L'\u7F09', MaskFromStr("JQ") },  // 缉
    { L'\u4E9F', MaskFromStr("JQ") },  // 亟
    { L'\u5C06', MaskFromStr("JQ") },  // 将
    { L'\u89C1', MaskFromStr("JX") },  // 见
    { L'\u964D', MaskFromStr("JX") },  // 降
    { L'\u6821', MaskFromStr("JX") },  // 校
    { L'\u89E3', MaskFromStr("JX") },  // 解
    { L'\u7CFB', MaskFromStr("JX") },  // 系
    { L'\u527F', MaskFromStr("JC") },  // 剿
    { L'\u5480', MaskFromStr("JZ") },  // 咀
    { L'\u6977', MaskFromStr("JK") },  // 楷
    { L'\u7F2A', MaskFromStr("JM") },  // 缪
    { L'\u5361', MaskFromStr("KQ") },  // 卡
    { L'\u58F3', MaskFromStr("KQ") },  // 壳
    { L'\u4E50', MaskFromStr("LY") },  // 乐
    { L'\u7387', MaskFromStr("LS") },  // 率
    { L'\u5F04', MaskFromStr("LN") },  // 弄
    { L'\u8513', MaskFromStr("MW") },  // 蔓
    { L'\u4E07', MaskFromStr("MW") },  // 万
    { L'\u65E0', MaskFromStr("MW") },  // 无
    { L'\u7C98', MaskFromStr("NZ") },  // 粘
    { L'\u759F', MaskFromStr("NY") },  // 疟
    { L'\u533A', MaskFromStr("OQ") },  // 区
    { L'\u70AE', MaskFromStr("PB") },  // 炮
    { L'\u6816', MaskFromStr("QX") },  // 栖
    { L'\u8E4A', MaskFromStr("QX") },  // 蹊
    { L'\u5238', MaskFromStr("QX") },  // 券
    { L'\u7EA4', MaskFromStr("QX") },  // 纤
    { L'\u53A6', MaskFromStr("SX") },  // 厦
    { L'\u7701', MaskFromStr("SX") },  // 省
    { L'\u5BBF', MaskFromStr("SX") },  // 宿
    { L'\u76DB', MaskFromStr("SC") },  // 盛
    { L'\u8BC6', MaskFromStr("SZ") },  // 识
    { L'\u5C5E', MaskFromStr("SZ") },  // 属
    { L'\u672F', MaskFromStr("SZ") },  // 术
    { L'\u8BF4', MaskFromStr("SY") },  // 说
    { L'\u6298', MaskFromStr("SZ") },  // 折
    { L'\u6C64', MaskFromStr("ST") },  // 汤
    { L'\u5018', MaskFromStr("TC") },  // 倘
    { L'\u5C3E', MaskFromStr("WY") },  // 尾
    { L'\u851A', MaskFromStr("WY") },  // 蔚
    { L'\u9057', MaskFromStr("WY") },  // 遗
    { L'\u5401', MaskFromStr("XY") },  // 吁
    { L'\u53F6', MaskFromStr("XY") },  // 叶
    { L'\u8F67', MaskFromStr("YZ") },  // 轧
};

int FindContiguousTokenMatch(const std::vector<uint64_t>& tokens, const std::vector<uint64_t>& qMasks) {
    size_t qLen = qMasks.size();
    size_t maxStart = tokens.size() - qLen;
    for (size_t start = 0; start <= maxStart; ++start) {
        bool allMatch = true;
        for (size_t k = 0; k < qLen; ++k) {
            if ((tokens[start + k] & qMasks[k]) == 0) {
                allMatch = false;
                break;
            }
        }
        if (allMatch) return static_cast<int>(start);
    }
    return -1;
}

bool TrySubsequenceTokenMatch(const std::vector<uint64_t>& tokens, const std::vector<uint64_t>& qMasks, int& totalGaps) {
    totalGaps = 0;
    size_t tIdx = 0;
    int lastMatch = -1;

    for (size_t q = 0; q < qMasks.size(); ++q) {
        uint64_t target = qMasks[q];
        bool matched = false;
        while (tIdx < tokens.size()) {
            if ((tokens[tIdx] & target) != 0) {
                if (lastMatch >= 0) {
                    totalGaps += static_cast<int>(tIdx) - lastMatch - 1;
                }
                lastMatch = static_cast<int>(tIdx);
                ++tIdx;
                matched = true;
                break;
            }
            ++tIdx;
        }
        if (!matched) return false;
    }
    return true;
}

} // namespace

SearchQuery::SearchQuery(std::wstring_view rawQuery) {
    text = TrimWide(rawQuery);
    initialMasks.reserve(text.size());
    for (wchar_t c : text) {
        if (!IsWideSpace(c)) {
            uint64_t bit = BitForChar(c);
            if (bit == 0) hasInvalidInitialChar = true;
            initialMasks.push_back(bit);
        }
    }
}

uint64_t PinyinMatcher::GetCharInitialMask(wchar_t ch) {
    if (ch < 0x4E00 || ch > 0x9FFF) return 0;
    uint8_t primary = LookupPackedPinyinInitial(static_cast<uint32_t>(ch - 0x4E00));
    uint64_t mask = primary ? BitForChar(static_cast<wchar_t>(primary)) : 0ULL;
    for (const auto& entry : kPolyphonic) {
        if (entry.ch == ch) {
            mask |= entry.mask;
            break;
        }
    }
    return mask;
}

void PinyinMatcher::BuildSearchTokens(std::wstring_view text, std::vector<uint64_t>& outTokens) {
    outTokens.clear();
    if (text.empty()) return;
    outTokens.reserve(text.size());

    size_t i = 0;
    while (i < text.size()) {
        wchar_t c = text[i];

        if (c >= 0x4E00 && c <= 0x9FFF) {
            uint64_t m = GetCharInitialMask(c);
            if (m != 0) outTokens.push_back(m);
            ++i;
            continue;
        }

        if (IsAsciiLetter(c)) {
            size_t start = i;
            size_t end = i + 1;
            bool hasLower = (c >= L'a' && c <= L'z');
            while (end < text.size() && IsAsciiLetter(text[end])) {
                if (text[end] >= L'a' && text[end] <= L'z') hasLower = true;
                ++end;
            }
            outTokens.push_back(BitForChar(c));
            if (hasLower) {
                for (size_t k = start + 1; k < end; ++k) {
                    if (text[k] >= L'A' && text[k] <= L'Z') {
                        outTokens.push_back(BitForChar(text[k]));
                    }
                }
            }
            i = end;
            continue;
        }

        if (c >= L'0' && c <= L'9') {
            outTokens.push_back(BitForChar(c));
            ++i;
            continue;
        }

        ++i;
    }
}

std::vector<uint64_t> PinyinMatcher::BuildSearchTokens(std::wstring_view text) {
    std::vector<uint64_t> tokens;
    BuildSearchTokens(text, tokens);
    return tokens;
}

int PinyinMatcher::MatchScore(std::wstring_view name,
                              const std::vector<uint64_t>& tokens,
                              std::wstring_view subtitle,
                              const SearchQuery& search) {
    if (search.text.empty()) return 1;

    // 1. Exact name match
    if (EqualsIgnoreCase(name, search.text)) return 1000;

    // 2. Direct name prefix match
    if (StartsWithIgnoreCase(name, search.text)) return 920;

    int bestInitialScore = 0;
    if (!search.hasInvalidInitialChar &&
        !search.initialMasks.empty() &&
        tokens.size() >= search.initialMasks.size()) {
        int contiguousIdx = FindContiguousTokenMatch(tokens, search.initialMasks);
        if (contiguousIdx == 0) {
            return search.initialMasks.size() == tokens.size() ? 900 : 860;
        } else if (contiguousIdx > 0) {
            bestInitialScore = 700 - std::min(contiguousIdx * 5, 50);
        } else {
            int gaps = 0;
            if (TrySubsequenceTokenMatch(tokens, search.initialMasks, gaps)) {
                bestInitialScore = std::max(520 - gaps * 10, 420);
            }
        }
    }

    // 5. Direct substring match inside name
    int subIdx = FindIgnoreCase(name, search.text);
    int subScore = (subIdx >= 0) ? (780 - std::min(subIdx * 3, 60)) : 0;

    int best = std::max(bestInitialScore, subScore);
    if (best > 0) return best;

    // 6. Fallback: subtitle / executable filename match
    if (!subtitle.empty() && FindIgnoreCase(subtitle, search.text) >= 0) {
        return 380;
    }

    return 0;
}

int PinyinMatcher::MatchScore(std::wstring_view name,
                              const std::vector<uint64_t>& tokens,
                              std::wstring_view subtitle,
                              std::wstring_view rawQuery) {
    return MatchScore(name, tokens, subtitle, SearchQuery(rawQuery));
}

} // namespace keyvoke
