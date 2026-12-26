using System;
using System.Reflection;
using Microsoft.Win32;

namespace GlobalHotkey.Services
{
    public static class AutoStartService
    {
        private const string RunKeyPath = @"Software\Microsoft\Windows\CurrentVersion\Run";
        private const string ValueName = "GlobalHotkey";

        public static bool IsEnabled()
        {
            string registered = GetRegisteredExePath();
            if (string.IsNullOrEmpty(registered)) return false;
            string current = Assembly.GetExecutingAssembly().Location;
            return string.Equals(registered, current, StringComparison.OrdinalIgnoreCase);
        }

        public static void SyncIfMoved()
        {
            string registered = GetRegisteredExePath();
            if (string.IsNullOrEmpty(registered)) return;
            string current = Assembly.GetExecutingAssembly().Location;
            if (!string.Equals(registered, current, StringComparison.OrdinalIgnoreCase))
            {
                SetEnabled(true);
            }
        }

        private static string GetRegisteredExePath()
        {
            try
            {
                using (RegistryKey key = Registry.CurrentUser.OpenSubKey(RunKeyPath, false))
                {
                    if (key == null) return null;
                    object val = key.GetValue(ValueName);
                    if (val == null) return null;
                    string raw = val.ToString().Trim();
                    if (raw.Length == 0) return null;
                    if (raw[0] == '"')
                    {
                        int endQuote = raw.IndexOf('"', 1);
                        return endQuote > 1 ? raw.Substring(1, endQuote - 1) : raw.Trim('"');
                    }
                    int space = raw.IndexOf(' ');
                    return space > 0 ? raw.Substring(0, space) : raw;
                }
            }
            catch
            {
                return null;
            }
        }

        public static void SetEnabled(bool enabled)
        {
            try
            {
                using (RegistryKey key = Registry.CurrentUser.OpenSubKey(RunKeyPath, true))
                {
                    if (key == null) return;
                    if (enabled)
                    {
                        string exePath = Assembly.GetExecutingAssembly().Location;
                        key.SetValue(ValueName, "\"" + exePath + "\"");
                    }
                    else
                    {
                        if (key.GetValue(ValueName) != null)
                        {
                            key.DeleteValue(ValueName, false);
                        }
                    }
                }
            }
            catch
            {
            }
        }
    }
}
