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
    }
}
