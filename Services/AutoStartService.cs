using System;
using System.Reflection;
using System.Threading;
using KeyVoke.Native;
using Microsoft.Win32;

namespace KeyVoke.Services
{
    public static class AutoStartService
    {
        private const string RunKeyPath = @"Software\Microsoft\Windows\CurrentVersion\Run";
        private const string ValueName = "KeyVoke";
        private const string LegacyValueName = "GlobalHotkey";
        private const string PackagedStartupTaskId = "KeyVokeStartup";

        public static bool IsEnabled()
        {
            if (Win32.IsPackagedApp)
            {
                return IsPackagedStartupEnabled();
            }

            string registered = GetRegisteredExePath();
            if (string.IsNullOrEmpty(registered)) return false;
            string current = Assembly.GetExecutingAssembly().Location;
            return string.Equals(registered, current, StringComparison.OrdinalIgnoreCase);
        }

        public static void SyncIfMoved()
        {
            if (Win32.IsPackagedApp) return;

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
            if (Win32.IsPackagedApp)
            {
                SetPackagedStartupEnabled(enabled);
                return;
            }

            try
            {
                using (RegistryKey key = Registry.CurrentUser.OpenSubKey(RunKeyPath, true))
                {
                    if (key == null) return;
                    if (enabled)
                    {
                        string exePath = Assembly.GetExecutingAssembly().Location;
                        key.SetValue(ValueName, "\"" + exePath + "\"");
                        if (key.GetValue(LegacyValueName) != null)
                        {
                            key.DeleteValue(LegacyValueName, false);
                        }
                    }
                    else
                    {
                        if (key.GetValue(ValueName) != null)
                        {
                            key.DeleteValue(ValueName, false);
                        }
                        if (key.GetValue(LegacyValueName) != null)
                        {
                            key.DeleteValue(LegacyValueName, false);
                        }
                    }
                }
            }
            catch
            {
            }
        }

        private static object GetPackagedStartupTask()
        {
            try
            {
                Type startupTaskType = Type.GetType("Windows.ApplicationModel.StartupTask, Windows.ApplicationModel, ContentType=WindowsRuntime", false);
                if (startupTaskType == null) return null;
                MethodInfo getAsync = startupTaskType.GetMethod("GetAsync", new Type[] { typeof(string) });
                if (getAsync == null) return null;
                object asyncOp = getAsync.Invoke(null, new object[] { PackagedStartupTaskId });
                return AwaitWinRtAsyncOperation(asyncOp);
            }
            catch
            {
                return null;
            }
        }

        private static bool IsPackagedStartupEnabled()
        {
            try
            {
                object task = GetPackagedStartupTask();
                if (task == null) return false;
                PropertyInfo stateProp = task.GetType().GetProperty("State");
                if (stateProp == null) return false;
                object stateObj = stateProp.GetValue(task, null);
                string state = stateObj != null ? stateObj.ToString() : string.Empty;
                return string.Equals(state, "Enabled", StringComparison.OrdinalIgnoreCase) ||
                       string.Equals(state, "EnabledByPolicy", StringComparison.OrdinalIgnoreCase);
            }
            catch
            {
                return false;
            }
        }

        private static void SetPackagedStartupEnabled(bool enabled)
        {
            try
            {
                object task = GetPackagedStartupTask();
                if (task == null) return;
                if (enabled)
                {
                    MethodInfo reqEnable = task.GetType().GetMethod("RequestEnableAsync", Type.EmptyTypes);
                    if (reqEnable != null)
                    {
                        object asyncOp = reqEnable.Invoke(task, null);
                        AwaitWinRtAsyncOperation(asyncOp);
                    }
                }
                else
                {
                    MethodInfo disable = task.GetType().GetMethod("Disable", Type.EmptyTypes);
                    if (disable != null)
                    {
                        disable.Invoke(task, null);
                    }
                }
            }
            catch
            {
            }
        }

        private static object AwaitWinRtAsyncOperation(object asyncOp)
        {
            if (asyncOp == null) return null;
            Type opType = asyncOp.GetType();
            PropertyInfo statusProp = opType.GetProperty("Status");
            MethodInfo getResults = opType.GetMethod("GetResults", Type.EmptyTypes);
            if (statusProp == null || getResults == null) return null;

            int waitedMs = 0;
            while (waitedMs < 3000)
            {
                object statusObj = statusProp.GetValue(asyncOp, null);
                string status = statusObj != null ? statusObj.ToString() : string.Empty;
                if (!string.Equals(status, "Started", StringComparison.OrdinalIgnoreCase))
                {
                    if (string.Equals(status, "Completed", StringComparison.OrdinalIgnoreCase))
                    {
                        return getResults.Invoke(asyncOp, null);
                    }
                    return null;
                }
                Thread.Sleep(15);
                waitedMs += 15;
            }
            return null;
        }
    }
}
