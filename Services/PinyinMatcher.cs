using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;

namespace KeyVoke.Services
{
    public static class PinyinMatcher
    {
        private static readonly CompareInfo ZhCnCompare = CultureInfo.GetCultureInfo("zh-CN").CompareInfo;

        // Verified exact lower boundaries in Windows zh-CN NLS Pinyin sort order across U+4E00..U+9FA5
        private static readonly string[] BoundaryChars = new string[]
        {
            "吖", "八", "攃", "咑", "妸", "发", "旮", "哈",
            "丌", "咔", "垃", "呒", "拏", "噢", "帊", "七",
            "冄", "仨", "他", "屲", "夕", "丫", "帀"
        };

        private static readonly char[] BoundaryLetters = new char[]
        {
            'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H',
            'J', 'K', 'L', 'M', 'N', 'O', 'P', 'Q',
            'R', 'S', 'T', 'W', 'X', 'Y', 'Z'
        };

        // Polyphonic Chinese characters with readings starting with different Pinyin initials
        private static readonly Dictionary<char, string> PolyphonicInitials = new Dictionary<char, string>
        {
            { '阿', "AE" }, { '艾', "AY" }, { '熬', "A" },
            { '扒', "BP" }, { '堡', "BP" }, { '暴', "BP" }, { '扁', "BP" }, { '便', "BP" }, { '泊', "BP" }, { '膀', "BP" }, { '辟', "BP" }, { '屏', "BP" }, { '瀑', "BP" }, { '秘', "BM" }, { '泌', "BM" }, { '佛', "BF" },
            { '参', "CS" }, { '藏', "CZ" }, { '曾', "CZ" }, { '查', "CZ" }, { '刹', "CS" }, { '禅', "CS" }, { '颤', "CZ" }, { '厂', "CA" }, { '长', "CZ" }, { '朝', "CZ" }, { '车', "CJ" }, { '称', "CT" }, { '澄', "CD" }, { '乘', "CS" }, { '匙', "CS" }, { '重', "CZ" }, { '仇', "CQ" }, { '臭', "CX" }, { '畜', "CX" }, { '传', "CZ" }, { '幢', "CZ" }, { '伺', "CS" }, { '攒', "CZ" }, { '撮', "CZ" }, { '单', "DSC" },
            { '大', "DT" }, { '呆', "DA" }, { '弹', "DT" }, { '当', "DT" }, { '得', "DT" }, { '的', "DT" }, { '地', "DT" }, { '调', "DT" }, { '丁', "DZ" }, { '都', "DT" }, { '读', "DT" }, { '提', "DT" }, { '石', "DS" },
            { '恶', "EW" }, { '哦', "EO" },
            { '番', "FP" }, { '脯', "FP" },
            { '给', "GJ" }, { '广', "GA" }, { '龟', "GJQ" }, { '柜', "GJ" }, { '合', "GH" }, { '红', "GH" }, { '夹', "GJ" }, { '贾', "GJ" }, { '颈', "GJ" }, { '句', "GJ" }, { '芥', "GJ" }, { '扛', "GK" }, { '括', "GK" },
            { '还', "HX" }, { '行', "HX" }, { '巷', "HX" }, { '吓', "HX" }, { '会', "HK" }, { '咳', "HK" }, { '吭', "HK" },
            { '奇', "JQ" }, { '齐', "JQ" }, { '期', "JQ" }, { '强', "JQ" }, { '圈', "JQ" }, { '稽', "JQ" }, { '缉', "JQ" }, { '亟', "JQ" }, { '将', "JQ" }, { '见', "JX" }, { '降', "JX" }, { '校', "JX" }, { '解', "JX" }, { '系', "JX" }, { '剿', "JC" }, { '咀', "JZ" }, { '楷', "JK" }, { '缪', "JM" },
            { '卡', "KQ" }, { '壳', "KQ" },
            { '乐', "LY" }, { '率', "LS" }, { '弄', "LN" },
            { '蔓', "MW" }, { '万', "MW" }, { '无', "MW" },
            { '粘', "NZ" }, { '疟', "NY" },
            { '区', "OQ" },
            { '炮', "PB" },
            { '栖', "QX" }, { '蹊', "QX" }, { '券', "QX" }, { '纤', "QX" },
            { '厦', "SX" }, { '省', "SX" }, { '宿', "SX" }, { '盛', "SC" }, { '识', "SZ" }, { '属', "SZ" }, { '术', "SZ" }, { '说', "SY" }, { '折', "SZ" }, { '汤', "ST" },
            { '倘', "TC" },
            { '尾', "WY" }, { '蔚', "WY" }, { '遗', "WY" },
            { '吁', "XY" }, { '叶', "XY" },
            { '轧', "YZ" }
        };

        private static readonly Dictionary<char, string> InitialCache = new Dictionary<char, string>();
        private static readonly object CacheLock = new object();

        public static string GetCharInitials(char ch)
        {
            if (ch < 0x4E00 || ch > 0x9FFF)
            {
                return string.Empty;
            }

            lock (CacheLock)
            {
                string cached;
                if (InitialCache.TryGetValue(ch, out cached))
                {
                    return cached;
                }
            }

            string poly;
            string computed;
            if (PolyphonicInitials.TryGetValue(ch, out poly))
            {
                computed = poly;
            }
            else
            {
                char single = LookupSingleInitial(ch);
                computed = single != '\0' ? single.ToString() : string.Empty;
            }

            // Ensure primary NLS initial is always included if polyphonic table missed it
            if (poly != null)
            {
                char primary = LookupSingleInitial(ch);
                if (primary != '\0' && computed.IndexOf(primary) < 0)
                {
                    computed = computed + primary;
                }
            }

            lock (CacheLock)
            {
                InitialCache[ch] = computed;
            }
            return computed;
        }

        private static char LookupSingleInitial(char ch)
        {
            string s = ch.ToString();
            int lo = 0;
            int hi = BoundaryChars.Length - 1;
            int found = -1;

            while (lo <= hi)
            {
                int mid = (lo + hi) >> 1;
                int cmp = ZhCnCompare.Compare(s, BoundaryChars[mid], CompareOptions.None);
                if (cmp >= 0)
                {
                    found = mid;
                    lo = mid + 1;
                }
                else
                {
                    hi = mid - 1;
                }
            }

            return found >= 0 ? BoundaryLetters[found] : '\0';
        }

        /// <summary>
        /// Tokenizes an app name into initial-letter sets.
        /// Examples:
        ///   "长江" -> ["CZ", "J"]
        ///   "通达信" -> ["T", "D", "X"]
        ///   "Tell Dax Xany" -> ["T", "D", "X"]
        ///   "Visual Studio Code" -> ["V", "S", "C"]
        ///   "PowerToys" -> ["P", "T"]
        /// </summary>
        public static List<string> BuildSearchTokens(string text)
        {
            var tokens = new List<string>();
            if (string.IsNullOrEmpty(text)) return tokens;

            int i = 0;
            while (i < text.Length)
            {
                char c = text[i];

                // Chinese character
                if (c >= 0x4E00 && c <= 0x9FFF)
                {
                    string initials = GetCharInitials(c);
                    if (!string.IsNullOrEmpty(initials))
                    {
                        tokens.Add(initials);
                    }
                    i++;
                    continue;
                }

                // ASCII letter -> split English words & CamelCase (e.g., Tell Dax Xany -> T,D,X; VSCode -> V,S,C)
                if (IsAsciiLetter(c))
                {
                    int start = i;
                    int end = i + 1;
                    bool hasLower = char.IsLower(c);
                    while (end < text.Length && IsAsciiLetter(text[end]))
                    {
                        if (char.IsLower(text[end])) hasLower = true;
                        end++;
                    }

                    tokens.Add(char.ToUpperInvariant(c).ToString());
                    if (hasLower)
                    {
                        for (int k = start + 1; k < end; k++)
                        {
                            if (char.IsUpper(text[k]))
                            {
                                tokens.Add(text[k].ToString());
                            }
                        }
                    }

                    i = end;
                    continue;
                }

                // Digits
                if (c >= '0' && c <= '9')
                {
                    tokens.Add(c.ToString());
                    i++;
                    continue;
                }

                i++;
            }

            return tokens;
        }

        /// <summary>
        /// Scores how well a query matches an app name + precomputed tokens + optional subtitle.
        /// Returns 0 if no match; higher score = better match.
        /// </summary>
        public static int MatchScore(string name, List<string> tokens, string subtitle, string rawQuery)
        {
            return MatchScore(name, tokens, subtitle, new SearchQuery(rawQuery));
        }

        internal struct SearchQuery
        {
            internal readonly string Text;
            internal readonly string Initials;

            internal SearchQuery(string query)
            {
                Text = (query ?? string.Empty).Trim();
                Initials = Text.Length == 0 ? string.Empty : NormalizeQuery(Text);
            }
        }

        internal static int MatchScore(string name, List<string> tokens, string subtitle, SearchQuery search)
        {
            string query = search.Text;
            if (query.Length == 0) return 1;

            string safeName = name ?? string.Empty;

            // 1. Exact name match
            if (string.Equals(safeName, query, StringComparison.OrdinalIgnoreCase))
            {
                return 1000;
            }

            // 2. Direct name prefix match
            if (safeName.StartsWith(query, StringComparison.OrdinalIgnoreCase))
            {
                return 920;
            }

            // Normalize alphanumeric query (strip spaces) for initial matching
            string compactQuery = search.Initials;
            int bestInitialScore = 0;

            if (compactQuery.Length > 0 && tokens != null && tokens.Count >= compactQuery.Length)
            {
                // 3. Contiguous token-initial match (supports polyphonic sets like CJ / ZJ -> 长江)
                int contiguousIdx = FindContiguousTokenMatch(tokens, compactQuery);
                if (contiguousIdx == 0)
                {
                    return compactQuery.Length == tokens.Count ? 900 : 860;
                }
                else if (contiguousIdx > 0)
                {
                    bestInitialScore = 700 - Math.Min(contiguousIdx * 5, 50);
                }
                else
                {
                    // 4. Subsequence token-initial match (e.g., CJZQ -> 长江证券)
                    int gaps;
                    if (TrySubsequenceTokenMatch(tokens, compactQuery, out gaps))
                    {
                        bestInitialScore = Math.Max(520 - gaps * 10, 420);
                    }
                }
            }

            // 5. Direct substring match inside name
            int subIdx = safeName.IndexOf(query, StringComparison.OrdinalIgnoreCase);
            int subScore = 0;
            if (subIdx >= 0)
            {
                subScore = 780 - Math.Min(subIdx * 3, 60);
            }

            int best = Math.Max(bestInitialScore, subScore);
            if (best > 0) return best;

            // 6. Fallback: subtitle / executable filename match
            if (!string.IsNullOrEmpty(subtitle) &&
                subtitle.IndexOf(query, StringComparison.OrdinalIgnoreCase) >= 0)
            {
                return 380;
            }

            return 0;
        }

        private static string NormalizeQuery(string query)
        {
            var sb = new StringBuilder(query.Length);
            for (int i = 0; i < query.Length; i++)
            {
                char c = query[i];
                if (!char.IsWhiteSpace(c))
                {
                    sb.Append(char.ToUpperInvariant(c));
                }
            }
            return sb.ToString();
        }

        private static int FindContiguousTokenMatch(List<string> tokens, string queryUpper)
        {
            int qLen = queryUpper.Length;
            int maxStart = tokens.Count - qLen;
            for (int start = 0; start <= maxStart; start++)
            {
                bool allMatch = true;
                for (int k = 0; k < qLen; k++)
                {
                    if (tokens[start + k].IndexOf(queryUpper[k]) < 0)
                    {
                        allMatch = false;
                        break;
                    }
                }
                if (allMatch) return start;
            }
            return -1;
        }

        private static bool TrySubsequenceTokenMatch(List<string> tokens, string queryUpper, out int totalGaps)
        {
            totalGaps = 0;
            int tIdx = 0;
            int lastMatch = -1;

            for (int q = 0; q < queryUpper.Length; q++)
            {
                char target = queryUpper[q];
                bool matched = false;
                while (tIdx < tokens.Count)
                {
                    if (tokens[tIdx].IndexOf(target) >= 0)
                    {
                        if (lastMatch >= 0)
                        {
                            totalGaps += (tIdx - lastMatch - 1);
                        }
                        lastMatch = tIdx;
                        tIdx++;
                        matched = true;
                        break;
                    }
                    tIdx++;
                }
                if (!matched) return false;
            }

            return true;
        }

        private static bool IsAsciiLetter(char c)
        {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        }
    }
}
