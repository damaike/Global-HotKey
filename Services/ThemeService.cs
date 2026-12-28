using System;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
using Microsoft.Win32;
using KeyVoke.Native;

namespace KeyVoke.Services
{
    public static class ThemeService
    {
        private const string PersonalizeKeyPath = @"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize";
        private static ResourceDictionary _currentThemeDict;
        private static bool _isDark;

        public static bool IsDark
        {
            get { return _isDark; }
        }

        public static event EventHandler ThemeChanged;

        // A tray-only session does not need to parse window resources or watch for theme changes.
        public static void EnsureInitialized()
        {
            if (_currentThemeDict != null) return;
            ApplySystemTheme();
            Application.Current.Resources.MergedDictionaries.Add(new ResourceDictionary
            {
                Source = new Uri("/KeyVoke;component/UI/Styles/Controls.xaml", UriKind.Relative)
            });
            SystemEvents.UserPreferenceChanged += OnUserPreferenceChanged;
        }

        public static void Shutdown()
        {
            if (_currentThemeDict != null)
                SystemEvents.UserPreferenceChanged -= OnUserPreferenceChanged;
        }

        private static void OnUserPreferenceChanged(object sender, UserPreferenceChangedEventArgs e)
        {
            if (e.Category == UserPreferenceCategory.General ||
                e.Category == UserPreferenceCategory.Color ||
                e.Category == UserPreferenceCategory.VisualStyle)
            {
                if (Application.Current != null)
                {
                    Application.Current.Dispatcher.BeginInvoke(new Action(ApplySystemTheme));
                }
            }
        }

        public static bool DetectSystemDarkMode()
        {
            try
            {
                using (RegistryKey key = Registry.CurrentUser.OpenSubKey(PersonalizeKeyPath, false))
                {
                    if (key != null)
                    {
                        object val = key.GetValue("AppsUseLightTheme");
                        if (val is int)
                        {
                            return ((int)val) == 0;
                        }
                    }
                }
            }
            catch
            {
            }
            return false;
        }

        public static void ApplySystemTheme()
        {
            bool dark = DetectSystemDarkMode();
            if (_currentThemeDict != null && _isDark == dark)
            {
                return;
            }

            _isDark = dark;
            string uriStr = dark
                ? "UI/Themes/DarkTheme.xaml"
                : "UI/Themes/LightTheme.xaml";

            var newDict = new ResourceDictionary
            {
                Source = new Uri("/KeyVoke;component/" + uriStr, UriKind.Relative)
            };

            if (Application.Current != null)
            {
                var merged = Application.Current.Resources.MergedDictionaries;
                for (int i = merged.Count - 1; i >= 0; i--)
                {
                    ResourceDictionary d = merged[i];
                    if (d == _currentThemeDict ||
                        (d.Source != null &&
                         (d.Source.OriginalString.EndsWith("LightTheme.xaml", StringComparison.OrdinalIgnoreCase) ||
                          d.Source.OriginalString.EndsWith("DarkTheme.xaml", StringComparison.OrdinalIgnoreCase))))
                    {
                        merged.RemoveAt(i);
                    }
                }
                merged.Insert(0, newDict);
                _currentThemeDict = newDict;

                foreach (Window win in Application.Current.Windows)
                {
                    ApplyWindowChromeAttributes(win);
                }
            }

            EventHandler handler = ThemeChanged;
            if (handler != null)
            {
                handler(null, EventArgs.Empty);
            }
        }

        public static void ApplyWindowChromeAttributes(Window window)
        {
            if (window == null) return;
            IntPtr hwnd = new WindowInteropHelper(window).Handle;
            if (hwnd == IntPtr.Zero) return;

            int useDark = _isDark ? 1 : 0;
            int size = Marshal.SizeOf(typeof(int));
            if (Win32.DwmSetWindowAttribute(hwnd, Win32.DWMWA_USE_IMMERSIVE_DARK_MODE, ref useDark, size) != 0)
            {
                Win32.DwmSetWindowAttribute(hwnd, Win32.DWMWA_USE_IMMERSIVE_DARK_MODE_BEFORE_20H1, ref useDark, size);
            }

            int cornerPref = Win32.DWMWCP_ROUND;
            Win32.DwmSetWindowAttribute(hwnd, Win32.DWMWA_WINDOW_CORNER_PREFERENCE, ref cornerPref, size);
        }
    }
}
