using System;
using System.Collections.Generic;
using System.Globalization;
using System.Runtime.Serialization;

namespace KeyVoke.Models
{
    public static class AppBranding
    {
        private static bool? _overrideSimplifiedChinese;

        public static void SetLanguageOverride(string lang)
        {
            if (string.IsNullOrEmpty(lang)) return;
            if (lang.StartsWith("zh", StringComparison.OrdinalIgnoreCase))
            {
                _overrideSimplifiedChinese = true;
            }
            else if (lang.StartsWith("en", StringComparison.OrdinalIgnoreCase))
            {
                _overrideSimplifiedChinese = false;
            }
        }

        public static bool IsSimplifiedChinese
        {
            get
            {
                if (_overrideSimplifiedChinese.HasValue) return _overrideSimplifiedChinese.Value;
                string name = CultureInfo.CurrentUICulture != null ? CultureInfo.CurrentUICulture.Name : string.Empty;
                return name.StartsWith("zh-CN", StringComparison.OrdinalIgnoreCase) ||
                       name.StartsWith("zh-SG", StringComparison.OrdinalIgnoreCase) ||
                       name.StartsWith("zh-Hans", StringComparison.OrdinalIgnoreCase);
            }
        }

        public static string DisplayName
        {
            get { return IsSimplifiedChinese ? "热键宝" : "KeyVoke"; }
        }

        public static string T(string zh, string en)
        {
            return IsSimplifiedChinese ? zh : en;
        }
    }

    public static class BuiltInActionIds
    {
        public const string WindowTwoThirds = "WindowTwoThirds";
        public const string WindowThreeQuarters = "WindowThreeQuarters";
        public const string VolumeDown = "VolumeDown";
        public const string VolumeUp = "VolumeUp";
    }

    public static class TargetKinds
    {
        public const string StartMenu = "StartMenu";
        public const string EdgePwa = "EdgePwa";
        public const string ChromePwa = "ChromePwa";
        public const string Uwp = "Uwp";
        public const string File = "File";

        public static string GetDisplayLabel(string kind)
        {
            if (kind == EdgePwa || kind == ChromePwa) return "PWA";
            if (kind == Uwp) return AppBranding.T("系统应用", "System");
            if (kind == File) return AppBranding.T("文件", "File");
            return AppBranding.T("应用", "App");
        }

        public static bool IsPwaAumid(string aumid)
        {
            if (string.IsNullOrEmpty(aumid)) return false;

            if (aumid.IndexOf("_crx_", StringComparison.OrdinalIgnoreCase) >= 0)
            {
                return true;
            }

            // Edge AppX-packaged PWAs use: <host>-<8-hex-hash>_<publisherId>!App
            // Example: chatgpt.com-DFCB3CE4_ch69rtgtz055j!App
            int bang = aumid.IndexOf('!');
            int underscore = aumid.LastIndexOf('_', bang > 0 ? bang : aumid.Length - 1);
            if (bang > 0 && underscore > 9)
            {
                int dash = aumid.LastIndexOf('-', underscore - 1);
                if (dash > 0 && (underscore - dash - 1) == 8)
                {
                    bool allHex = true;
                    for (int i = dash + 1; i < underscore; i++)
                    {
                        char c = aumid[i];
                        bool isHex = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
                        if (!isHex) { allHex = false; break; }
                    }
                    if (allHex)
                    {
                        return true;
                    }
                }
            }

            return false;
        }

        public static bool IsSystemUwpAumid(string aumid)
        {
            if (string.IsNullOrEmpty(aumid)) return false;
            return aumid.StartsWith("Microsoft.", StringComparison.OrdinalIgnoreCase) ||
                   aumid.StartsWith("MicrosoftWindows.", StringComparison.OrdinalIgnoreCase) ||
                   aumid.StartsWith("Windows.", StringComparison.OrdinalIgnoreCase);
        }
    }

    [DataContract]
    public class BuiltInActionConfig
    {
        [DataMember(Order = 1)]
        public string ActionId { get; set; }

        [DataMember(Order = 2)]
        public bool Enabled { get; set; }

        [DataMember(Order = 3)]
        public HotkeyBinding Hotkey { get; set; }

        public BuiltInActionConfig()
        {
            Enabled = true;
            Hotkey = new HotkeyBinding();
        }
    }

    [DataContract]
    public class CustomHotkeyEntry
    {
        [DataMember(Order = 1)]
        public string Id { get; set; }

        [DataMember(Order = 2)]
        public string Name { get; set; }

        [DataMember(Order = 3)]
        public string Kind { get; set; }

        [DataMember(Order = 4)]
        public string Target { get; set; }

        [DataMember(Order = 5)]
        public string Arguments { get; set; }

        [DataMember(Order = 6)]
        public string WorkingDirectory { get; set; }

        [DataMember(Order = 7)]
        public string AppUserModelId { get; set; }

        [DataMember(Order = 8)]
        public string ExecutablePath { get; set; }

        [DataMember(Order = 9)]
        public string IconPath { get; set; }

        [DataMember(Order = 10)]
        public int IconIndex { get; set; }

        [DataMember(Order = 11)]
        public bool Enabled { get; set; }

        [DataMember(Order = 12)]
        public HotkeyBinding Hotkey { get; set; }

        public CustomHotkeyEntry()
        {
            Id = Guid.NewGuid().ToString("N");
            Kind = TargetKinds.StartMenu;
            Enabled = true;
            Hotkey = new HotkeyBinding();
        }

        public CustomHotkeyEntry Clone()
        {
            return new CustomHotkeyEntry
            {
                Id = Id,
                Name = Name,
                Kind = Kind,
                Target = Target,
                Arguments = Arguments,
                WorkingDirectory = WorkingDirectory,
                AppUserModelId = AppUserModelId,
                ExecutablePath = ExecutablePath,
                IconPath = IconPath,
                IconIndex = IconIndex,
                Enabled = Enabled,
                Hotkey = Hotkey != null ? Hotkey.Clone() : new HotkeyBinding()
            };
        }
    }

    public static class CustomSortModes
    {
        public const string Default = "";
        public const string Name = "Name";
        public const string Hotkey = "Hotkey";
    }

    [DataContract]
    public class AppConfig
    {
        [DataMember(Order = 1)]
        public bool ShowVolumeOsd { get; set; }

        [DataMember(Order = 2)]
        public List<BuiltInActionConfig> BuiltInActions { get; set; }

        [DataMember(Order = 3)]
        public List<CustomHotkeyEntry> CustomHotkeys { get; set; }

        [DataMember(Order = 4)]
        public bool StartMinimizedToTray { get; set; }

        [DataMember(Order = 5)]
        public string CustomSortBy { get; set; }

        [DataMember(Order = 6)]
        public bool CustomSortDescending { get; set; }

        public AppConfig()
        {
            ShowVolumeOsd = true;
            StartMinimizedToTray = false;
            CustomSortBy = CustomSortModes.Default;
            CustomSortDescending = false;
            BuiltInActions = new List<BuiltInActionConfig>();
            CustomHotkeys = new List<CustomHotkeyEntry>();
        }

        public static HotkeyBinding GetDefaultBuiltInHotkey(string actionId)
        {
            if (actionId == BuiltInActionIds.WindowTwoThirds)
                return new HotkeyBinding(HotkeyBinding.MOD_WIN, 0x78); // Win + F9
            if (actionId == BuiltInActionIds.WindowThreeQuarters)
                return new HotkeyBinding(HotkeyBinding.MOD_WIN, 0x79); // Win + F10
            if (actionId == BuiltInActionIds.VolumeDown)
                return new HotkeyBinding(HotkeyBinding.MOD_WIN, 0x7A); // Win + F11
            if (actionId == BuiltInActionIds.VolumeUp)
                return new HotkeyBinding(HotkeyBinding.MOD_WIN, 0x7B); // Win + F12
            return new HotkeyBinding();
        }

        public static string GetBuiltInTitle(string actionId)
        {
            if (actionId == BuiltInActionIds.WindowTwoThirds) return AppBranding.T("窗口居中 · 2/3 宽", "Center Window · 2/3 Width");
            if (actionId == BuiltInActionIds.WindowThreeQuarters) return AppBranding.T("窗口居中 · 3/4 宽", "Center Window · 3/4 Width");
            if (actionId == BuiltInActionIds.VolumeDown) return AppBranding.T("减小音量 4%", "Volume Down 4%");
            if (actionId == BuiltInActionIds.VolumeUp) return AppBranding.T("增大音量 4%", "Volume Up 4%");
            return actionId;
        }

        public static string GetBuiltInDescription(string actionId)
        {
            if (actionId == BuiltInActionIds.WindowTwoThirds) return AppBranding.T("垂直撑满工作区，居中并设为 2/3 宽；再次按下恢复原大小与位置", "Fill workspace height, center horizontally at 2/3 width; press again to restore");
            if (actionId == BuiltInActionIds.WindowThreeQuarters) return AppBranding.T("垂直撑满工作区，居中并设为 3/4 宽；再次按下恢复原大小与位置", "Fill workspace height, center horizontally at 3/4 width; press again to restore");
            if (actionId == BuiltInActionIds.VolumeDown) return AppBranding.T("系统主音量数值精确降低 4%", "Decrease master system volume by 4%");
            if (actionId == BuiltInActionIds.VolumeUp) return AppBranding.T("系统主音量数值精确提高 4%（静音时自动取消静音）", "Increase master system volume by 4% (auto-unmutes if muted)");
            return "";
        }

        public static AppConfig CreateDefault()
        {
            var cfg = new AppConfig();
            cfg.EnsureBuiltInDefaults();
            return cfg;
        }

        public void EnsureBuiltInDefaults()
        {
            if (BuiltInActions == null) BuiltInActions = new List<BuiltInActionConfig>();
            if (CustomHotkeys == null) CustomHotkeys = new List<CustomHotkeyEntry>();

            string[] ids = new string[]
            {
                BuiltInActionIds.WindowTwoThirds,
                BuiltInActionIds.WindowThreeQuarters,
                BuiltInActionIds.VolumeDown,
                BuiltInActionIds.VolumeUp
            };

            var ordered = new List<BuiltInActionConfig>();
            foreach (string id in ids)
            {
                BuiltInActionConfig existing = null;
                for (int i = 0; i < BuiltInActions.Count; i++)
                {
                    if (BuiltInActions[i].ActionId == id)
                    {
                        existing = BuiltInActions[i];
                        break;
                    }
                }
                if (existing == null)
                {
                    existing = new BuiltInActionConfig
                    {
                        ActionId = id,
                        Enabled = true,
                        Hotkey = GetDefaultBuiltInHotkey(id)
                    };
                }
                else if (existing.Hotkey == null)
                {
                    existing.Hotkey = GetDefaultBuiltInHotkey(id);
                }
                ordered.Add(existing);
            }

            for (int i = 0; i < BuiltInActions.Count; i++)
            {
                BuiltInActionConfig act = BuiltInActions[i];
                if (act != null && !ordered.Contains(act))
                {
                    ordered.Add(act);
                }
            }
            BuiltInActions = ordered;

            // Auto-migrate previously saved Edge/Chrome AppX PWA or third-party MSIX entries from Uwp
            for (int i = 0; i < CustomHotkeys.Count; i++)
            {
                CustomHotkeyEntry entry = CustomHotkeys[i];
                if (entry != null && entry.Kind == TargetKinds.Uwp && !string.IsNullOrEmpty(entry.AppUserModelId))
                {
                    if (TargetKinds.IsPwaAumid(entry.AppUserModelId))
                    {
                        entry.Kind = entry.AppUserModelId.StartsWith("Chrome", StringComparison.OrdinalIgnoreCase)
                            ? TargetKinds.ChromePwa
                            : TargetKinds.EdgePwa;
                    }
                    else if (!TargetKinds.IsSystemUwpAumid(entry.AppUserModelId))
                    {
                        entry.Kind = TargetKinds.StartMenu;
                    }
                }
            }
        }
    }
}
