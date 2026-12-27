using System;
using System.Collections.Generic;
using System.Runtime.Serialization;
using System.Windows.Input;

namespace GlobalHotkey.Models
{
    [DataContract]
    public class HotkeyBinding
    {
        public const uint MOD_ALT = 0x0001;
        public const uint MOD_CONTROL = 0x0002;
        public const uint MOD_SHIFT = 0x0004;
        public const uint MOD_WIN = 0x0008;

        [DataMember(Order = 1)]
        public uint Modifiers { get; set; }

        [DataMember(Order = 2)]
        public uint VirtualKey { get; set; }

        public HotkeyBinding()
        {
        }

        public HotkeyBinding(uint modifiers, uint virtualKey)
        {
            Modifiers = modifiers;
            VirtualKey = virtualKey;
        }

        public bool IsValid
        {
            get { return VirtualKey != 0 && Modifiers != 0; }
        }

        public HotkeyBinding Clone()
        {
            return new HotkeyBinding(Modifiers, VirtualKey);
        }

        public bool EqualsBinding(HotkeyBinding other)
        {
            if (other == null) return false;
            return Modifiers == other.Modifiers && VirtualKey == other.VirtualKey;
        }

        /// <summary>
        /// 按快捷键正序比较：
        /// 1. 有效快捷键优先于未设置
        /// 2. 按键总数少优先（两键 > 三键 > 四键）
        /// 3. 修饰键优先级：Ctrl > Alt > Shift > Win（按优先级序列字典序比较）
        /// 4. 主键类别：字母 > 数字 > 标点符号 > 方向键 > Fx > 其他功能键
        /// 5. 同类主键按自身自然顺序升序
        /// </summary>
        public static int CompareForSort(HotkeyBinding a, HotkeyBinding b)
        {
            bool aValid = a != null && a.IsValid;
            bool bValid = b != null && b.IsValid;
            if (!aValid && !bValid) return 0;
            if (!aValid) return 1;
            if (!bValid) return -1;

            int aModCount = CountModifiers(a.Modifiers);
            int bModCount = CountModifiers(b.Modifiers);
            if (aModCount != bModCount)
            {
                return aModCount.CompareTo(bModCount);
            }

            int modRankA = GetModifierOrderRank(a.Modifiers);
            int modRankB = GetModifierOrderRank(b.Modifiers);
            if (modRankA != modRankB)
            {
                return modRankA.CompareTo(modRankB);
            }

            int aCat = GetPrimaryKeyCategory(a.VirtualKey);
            int bCat = GetPrimaryKeyCategory(b.VirtualKey);
            if (aCat != bCat)
            {
                return aCat.CompareTo(bCat);
            }

            int aSub = GetPrimaryKeySubOrder(a.VirtualKey);
            int bSub = GetPrimaryKeySubOrder(b.VirtualKey);
            if (aSub != bSub)
            {
                return aSub.CompareTo(bSub);
            }

            return string.Compare(
                GetVirtualKeyDisplayName(a.VirtualKey),
                GetVirtualKeyDisplayName(b.VirtualKey),
                StringComparison.OrdinalIgnoreCase);
        }

        private static int CountModifiers(uint modifiers)
        {
            int count = 0;
            if ((modifiers & MOD_CONTROL) != 0) count++;
            if ((modifiers & MOD_ALT) != 0) count++;
            if ((modifiers & MOD_SHIFT) != 0) count++;
            if ((modifiers & MOD_WIN) != 0) count++;
            return count;
        }

        private static int GetModifierOrderRank(uint modifiers)
        {
            // 按优先级 Ctrl(1) < Alt(2) < Shift(3) < Win(4) 编码为 4 位 8 进制数，
            // 在修饰键数量相同时，数值大小严格等价于修饰键优先级序列的字典序。
            int rank = 0;
            if ((modifiers & MOD_CONTROL) != 0) rank = (rank << 3) | 1;
            if ((modifiers & MOD_ALT) != 0) rank = (rank << 3) | 2;
            if ((modifiers & MOD_SHIFT) != 0) rank = (rank << 3) | 3;
            if ((modifiers & MOD_WIN) != 0) rank = (rank << 3) | 4;
            return rank;
        }

        private static int GetPrimaryKeyCategory(uint vk)
        {
            // 1: 字母 A-Z
            if (vk >= 0x41 && vk <= 0x5A) return 1;

            // 2: 数字 0-9 / Num0-Num9
            if ((vk >= 0x30 && vk <= 0x39) || (vk >= 0x60 && vk <= 0x69)) return 2;

            // 3: 标点符号（含 OEM 标点与小键盘运算符）
            if ((vk >= 0xBA && vk <= 0xC0) ||
                (vk >= 0xDB && vk <= 0xDF) ||
                vk == 0xE2 ||
                vk == 0x6A || vk == 0x6B || vk == 0x6D || vk == 0x6E || vk == 0x6F)
            {
                return 3;
            }

            // 4: 方向键 Left/Up/Right/Down
            if (vk >= 0x25 && vk <= 0x28) return 4;

            // 5: Fx (F1-F24)
            if (vk >= 0x70 && vk <= 0x87) return 5;

            // 6: 其他功能键
            return 6;
        }

        private static int GetPrimaryKeySubOrder(uint vk)
        {
            // 数字类：主键盘 0-9 排在小键盘 Num0-Num9 前面
            if (vk >= 0x30 && vk <= 0x39) return (int)(vk - 0x30);
            if (vk >= 0x60 && vk <= 0x69) return 100 + (int)(vk - 0x60);
            return (int)vk;
        }

        public List<string> GetKeyTokens()
        {
            var tokens = new List<string>();
            if ((Modifiers & MOD_CONTROL) != 0) tokens.Add("Ctrl");
            if ((Modifiers & MOD_ALT) != 0) tokens.Add("Alt");
            if ((Modifiers & MOD_SHIFT) != 0) tokens.Add("Shift");
            if ((Modifiers & MOD_WIN) != 0) tokens.Add("Win");
            if (VirtualKey != 0) tokens.Add(GetVirtualKeyDisplayName(VirtualKey));
            return tokens;
        }

        public string DisplayText
        {
            get
            {
                if (!IsValid) return "未设置";
                return string.Join(" + ", GetKeyTokens().ToArray());
            }
        }

        public static string GetVirtualKeyDisplayName(uint vk)
        {
            if (vk >= 0x30 && vk <= 0x39) return ((char)vk).ToString();
            if (vk >= 0x41 && vk <= 0x5A) return ((char)vk).ToString();
            if (vk >= 0x70 && vk <= 0x87) return "F" + (vk - 0x70 + 1);
            if (vk >= 0x60 && vk <= 0x69) return "Num" + (vk - 0x60);

            switch (vk)
            {
                case 0x20: return "Space";
                case 0x09: return "Tab";
                case 0x0D: return "Enter";
                case 0x08: return "Backspace";
                case 0x1B: return "Esc";
                case 0x21: return "PgUp";
                case 0x22: return "PgDn";
                case 0x23: return "End";
                case 0x24: return "Home";
                case 0x25: return "Left";
                case 0x26: return "Up";
                case 0x27: return "Right";
                case 0x28: return "Down";
                case 0x2D: return "Ins";
                case 0x2E: return "Del";
                case 0xBA: return ";";
                case 0xBB: return "=";
                case 0xBC: return ",";
                case 0xBD: return "-";
                case 0xBE: return ".";
                case 0xBF: return "/";
                case 0xC0: return "`";
                case 0xDB: return "[";
                case 0xDC: return "\\";
                case 0xDD: return "]";
                case 0xDE: return "'";
                case 0x6A: return "Num*";
                case 0x6B: return "Num+";
                case 0x6D: return "Num-";
                case 0x6E: return "Num.";
                case 0x6F: return "Num/";
                default:
                    Key wpfKey = KeyInterop.KeyFromVirtualKey((int)vk);
                    return wpfKey != Key.None ? wpfKey.ToString() : ("VK_" + vk.ToString("X2"));
            }
        }

        public static bool IsModifierVirtualKey(uint vk)
        {
            return vk == 0x10 || vk == 0x11 || vk == 0x12 ||
                   vk == 0xA0 || vk == 0xA1 ||
                   vk == 0xA2 || vk == 0xA3 ||
                   vk == 0xA4 || vk == 0xA5 ||
                   vk == 0x5B || vk == 0x5C;
        }

        public static bool TryParse(string text, out HotkeyBinding binding)
        {
            binding = new HotkeyBinding();
            if (string.IsNullOrWhiteSpace(text)) return false;
            string trimmed = text.Trim();
            if (trimmed == "未设置") return false;

            string[] parts = trimmed.Split('+');
            uint mods = 0;
            uint vk = 0;

            for (int i = 0; i < parts.Length; i++)
            {
                string token = parts[i].Trim();
                if (token.Length == 0) continue;
                string upper = token.ToUpperInvariant();

                if (upper == "CTRL" || upper == "CONTROL")
                {
                    mods |= MOD_CONTROL;
                }
                else if (upper == "ALT")
                {
                    mods |= MOD_ALT;
                }
                else if (upper == "SHIFT")
                {
                    mods |= MOD_SHIFT;
                }
                else if (upper == "WIN" || upper == "WINDOWS" || upper == "META")
                {
                    mods |= MOD_WIN;
                }
                else
                {
                    uint parsedVk = ParseVirtualKeyName(token);
                    if (parsedVk == 0) return false;
                    vk = parsedVk;
                }
            }

            if (mods == 0 || vk == 0) return false;
            binding = new HotkeyBinding(mods, vk);
            return true;
        }

        private static uint ParseVirtualKeyName(string token)
        {
            if (string.IsNullOrEmpty(token)) return 0;
            string upper = token.ToUpperInvariant();

            if (upper.Length == 1)
            {
                char c = upper[0];
                if (c >= '0' && c <= '9') return (uint)c;
                if (c >= 'A' && c <= 'Z') return (uint)c;
                switch (c)
                {
                    case ';': return 0xBA;
                    case '=': return 0xBB;
                    case ',': return 0xBC;
                    case '-': return 0xBD;
                    case '.': return 0xBE;
                    case '/': return 0xBF;
                    case '`': return 0xC0;
                    case '[': return 0xDB;
                    case '\\': return 0xDC;
                    case ']': return 0xDD;
                    case '\'': return 0xDE;
                }
            }

            if (upper.StartsWith("F") && upper.Length >= 2 && upper.Length <= 3)
            {
                int fNum;
                if (int.TryParse(upper.Substring(1), out fNum) && fNum >= 1 && fNum <= 24)
                {
                    return (uint)(0x70 + fNum - 1);
                }
            }

            if (upper.StartsWith("NUM") && upper.Length == 4)
            {
                char n = upper[3];
                if (n >= '0' && n <= '9') return (uint)(0x60 + (n - '0'));
                if (n == '*') return 0x6A;
                if (n == '+') return 0x6B;
                if (n == '-') return 0x6D;
                if (n == '.') return 0x6E;
                if (n == '/') return 0x6F;
            }

            if (upper.StartsWith("VK_") && upper.Length > 3)
            {
                uint hexVk;
                if (uint.TryParse(upper.Substring(3), System.Globalization.NumberStyles.HexNumber, null, out hexVk))
                {
                    return hexVk;
                }
            }

            switch (upper)
            {
                case "SPACE": return 0x20;
                case "TAB": return 0x09;
                case "ENTER":
                case "RETURN": return 0x0D;
                case "BACKSPACE":
                case "BACK": return 0x08;
                case "ESC":
                case "ESCAPE": return 0x1B;
                case "PGUP":
                case "PAGEUP": return 0x21;
                case "PGDN":
                case "PAGEDOWN": return 0x22;
                case "END": return 0x23;
                case "HOME": return 0x24;
                case "LEFT": return 0x25;
                case "UP": return 0x26;
                case "RIGHT": return 0x27;
                case "DOWN": return 0x28;
                case "INS":
                case "INSERT": return 0x2D;
                case "DEL":
                case "DELETE": return 0x2E;
            }

            Key wpfKey;
            if (Enum.TryParse<Key>(token, true, out wpfKey) && wpfKey != Key.None)
            {
                return (uint)KeyInterop.VirtualKeyFromKey(wpfKey);
            }

            return 0;
        }
    }
}
