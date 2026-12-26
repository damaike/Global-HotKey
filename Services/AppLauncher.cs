using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using GlobalHotkey.Models;
using GlobalHotkey.Native;

namespace GlobalHotkey.Services
{
    public static class AppLauncher
    {
        public static void LaunchOrActivate(CustomHotkeyEntry entry)
        {
            if (entry == null) return;

            IntPtr existing = FindExistingWindow(entry);
            if (existing != IntPtr.Zero)
            {
                ActivateWindow(existing);
                return;
            }

            LaunchNew(entry);
        }

        private static IntPtr FindExistingWindow(CustomHotkeyEntry entry)
        {
            string expectedAumid = entry.AppUserModelId ?? string.Empty;
            string expectedExe = entry.ExecutablePath ?? string.Empty;
            string expectedAppId = AppDiscoveryService.ExtractChromiumAppId(entry.Arguments);
            string expectedName = entry.Name ?? string.Empty;
            bool isPwa = (entry.Kind == TargetKinds.EdgePwa || entry.Kind == TargetKinds.ChromePwa);
            bool isFile = (entry.Kind == TargetKinds.File);
            bool isUwp = (entry.Kind == TargetKinds.Uwp);

            string fileNameWithExt = isFile && !string.IsNullOrEmpty(entry.Target) ? Path.GetFileName(entry.Target) : string.Empty;
            string fileNameNoExt = isFile && !string.IsNullOrEmpty(entry.Target) ? Path.GetFileNameWithoutExtension(entry.Target) : string.Empty;

            IntPtr aumidMatch = IntPtr.Zero;
            IntPtr exeMatch = IntPtr.Zero;
            IntPtr titleMatch = IntPtr.Zero;

            Win32.EnumWindows(delegate(IntPtr hWnd, IntPtr lParam)
            {
                if (!IsCandidateAppWindow(hWnd)) return true;

                // 1. Check AUMID (highest accuracy for Edge/Chrome PWAs and UWP apps)
                if (!string.IsNullOrEmpty(expectedAumid) || !string.IsNullOrEmpty(expectedAppId))
                {
                    string winAumid = Win32.GetWindowAppUserModelId(hWnd);
                    if (!string.IsNullOrEmpty(winAumid))
                    {
                        if (!string.IsNullOrEmpty(expectedAumid) &&
                            string.Equals(winAumid, expectedAumid, StringComparison.OrdinalIgnoreCase))
                        {
                            aumidMatch = hWnd;
                            return false;
                        }
                        if (!string.IsNullOrEmpty(expectedAppId) &&
                            winAumid.IndexOf(expectedAppId, StringComparison.OrdinalIgnoreCase) >= 0)
                        {
                            aumidMatch = hWnd;
                            return false;
                        }
                    }
                }

                uint pid;
                Win32.GetWindowThreadProcessId(hWnd, out pid);
                string procPath = Win32.GetProcessImagePath(pid);
                string procFileName = !string.IsNullOrEmpty(procPath) ? Path.GetFileName(procPath) : string.Empty;
                string title = Win32.GetWindowTitle(hWnd);

                // 2. Desktop application executable path match (never match generic browser exe for PWAs)
                if (!isPwa && !isFile && !isUwp && !string.IsNullOrEmpty(expectedExe) && !string.IsNullOrEmpty(procPath))
                {
                    if (string.Equals(procPath, expectedExe, StringComparison.OrdinalIgnoreCase))
                    {
                        if (exeMatch == IntPtr.Zero) exeMatch = hWnd;
                    }
                    else
                    {
                        string expectedFileName = Path.GetFileName(expectedExe);
                        if (!string.IsNullOrEmpty(expectedFileName) &&
                            string.Equals(procFileName, expectedFileName, StringComparison.OrdinalIgnoreCase))
                        {
                            if (exeMatch == IntPtr.Zero) exeMatch = hWnd;
                        }
                    }
                }

                // 3. Fallback title match for PWAs, UWP apps, or open files
                if (titleMatch == IntPtr.Zero && !string.IsNullOrEmpty(title))
                {
                    if (isPwa)
                    {
                        bool isBrowserProc =
                            (entry.Kind == TargetKinds.EdgePwa && string.Equals(procFileName, "msedge.exe", StringComparison.OrdinalIgnoreCase)) ||
                            (entry.Kind == TargetKinds.ChromePwa && string.Equals(procFileName, "chrome.exe", StringComparison.OrdinalIgnoreCase));

                        string cleanPwaName = expectedName;
                        if (cleanPwaName.EndsWith(" PWA", StringComparison.OrdinalIgnoreCase) && cleanPwaName.Length > 4)
                        {
                            cleanPwaName = cleanPwaName.Substring(0, cleanPwaName.Length - 4).Trim();
                        }

                        if (isBrowserProc && !string.IsNullOrEmpty(cleanPwaName) &&
                            title.IndexOf(cleanPwaName, StringComparison.OrdinalIgnoreCase) >= 0)
                        {
                            string winAumid = Win32.GetWindowAppUserModelId(hWnd);
                            // Avoid matching a different PWA with a different _crx_ id
                            if (string.IsNullOrEmpty(winAumid) ||
                                winAumid.IndexOf("_crx_", StringComparison.OrdinalIgnoreCase) < 0)
                            {
                                titleMatch = hWnd;
                            }
                        }
                    }
                    else if (isUwp || (!isPwa && !isFile && !string.IsNullOrEmpty(entry.AppUserModelId)))
                    {
                        if (!string.IsNullOrEmpty(expectedName) &&
                            (string.Equals(title, expectedName, StringComparison.OrdinalIgnoreCase) ||
                             (string.Equals(procFileName, "ApplicationFrameHost.exe", StringComparison.OrdinalIgnoreCase) &&
                              title.IndexOf(expectedName, StringComparison.OrdinalIgnoreCase) >= 0)))
                        {
                            titleMatch = hWnd;
                        }
                    }
                    else if (isFile)
                    {
                        if ((!string.IsNullOrEmpty(fileNameWithExt) && title.IndexOf(fileNameWithExt, StringComparison.OrdinalIgnoreCase) >= 0) ||
                            (!string.IsNullOrEmpty(fileNameNoExt) && fileNameNoExt.Length >= 2 && title.IndexOf(fileNameNoExt, StringComparison.OrdinalIgnoreCase) >= 0))
                        {
                            titleMatch = hWnd;
                        }
                    }
                }

                return true;
            }, IntPtr.Zero);

            if (aumidMatch != IntPtr.Zero) return aumidMatch;
            if (exeMatch != IntPtr.Zero) return exeMatch;
            return titleMatch;
        }

        private static bool IsCandidateAppWindow(IntPtr hWnd)
        {
            if (!Win32.IsWindowVisible(hWnd)) return false;
            if (Win32.IsWindowCloaked(hWnd)) return false;

            int exStyle = Win32.GetWindowLong(hWnd, Win32.GWL_EXSTYLE);
            if ((exStyle & Win32.WS_EX_TOOLWINDOW) != 0) return false;

            string title = Win32.GetWindowTitle(hWnd);
            if (string.IsNullOrWhiteSpace(title)) return false;

            string cls = Win32.GetWindowClassName(hWnd);
            if (string.Equals(cls, "Progman", StringComparison.OrdinalIgnoreCase) ||
                string.Equals(cls, "WorkerW", StringComparison.OrdinalIgnoreCase) ||
                string.Equals(cls, "Shell_TrayWnd", StringComparison.OrdinalIgnoreCase))
            {
                return false;
            }

            return true;
        }

        private static void ActivateWindow(IntPtr hWnd)
        {
            if (Win32.GetForegroundWindow() == hWnd && !Win32.IsIconic(hWnd))
            {
                return;
            }

            if (Win32.IsIconic(hWnd))
            {
                Win32.ShowWindow(hWnd, Win32.SW_RESTORE);
            }

            IntPtr fgWnd = Win32.GetForegroundWindow();
            uint curThread = Win32.GetCurrentThreadId();
            uint fgPid;
            uint fgThread = fgWnd != IntPtr.Zero ? Win32.GetWindowThreadProcessId(fgWnd, out fgPid) : 0;
            uint targetPid;
            uint targetThread = Win32.GetWindowThreadProcessId(hWnd, out targetPid);

            bool attachedFg = false;
            bool attachedTarget = false;
            try
            {
                if (fgThread != 0 && fgThread != curThread)
                {
                    attachedFg = Win32.AttachThreadInput(curThread, fgThread, true);
                }
                if (targetThread != 0 && targetThread != curThread && targetThread != fgThread)
                {
                    attachedTarget = Win32.AttachThreadInput(curThread, targetThread, true);
                }

                Win32.BringWindowToTop(hWnd);
                Win32.SetForegroundWindow(hWnd);
            }
            finally
            {
                if (attachedTarget) Win32.AttachThreadInput(curThread, targetThread, false);
                if (attachedFg) Win32.AttachThreadInput(curThread, fgThread, false);
            }
        }

        private static void LaunchNew(CustomHotkeyEntry entry)
        {
            try
            {
                if (!string.IsNullOrEmpty(entry.Target) &&
                    entry.Target.StartsWith("shell:AppsFolder\\", StringComparison.OrdinalIgnoreCase))
                {
                    if (!IsSafeShellAppsTarget(entry.Target)) return;
                    Process.Start(new ProcessStartInfo
                    {
                        FileName = "explorer.exe",
                        Arguments = entry.Target,
                        UseShellExecute = true
                    });
                    return;
                }

                if (entry.Kind == TargetKinds.Uwp && !string.IsNullOrEmpty(entry.AppUserModelId))
                {
                    string shellArg = "shell:AppsFolder\\" + entry.AppUserModelId;
                    if (!IsSafeShellAppsTarget(shellArg)) return;
                    Process.Start(new ProcessStartInfo
                    {
                        FileName = "explorer.exe",
                        Arguments = shellArg,
                        UseShellExecute = true
                    });
                    return;
                }

                if (string.IsNullOrEmpty(entry.Target)) return;

                var psi = new ProcessStartInfo
                {
                    FileName = entry.Target,
                    UseShellExecute = true
                };

                // Only pass explicit arguments when launching an executable directly (not .lnk, which carries its own args)
                if (!entry.Target.EndsWith(".lnk", StringComparison.OrdinalIgnoreCase) &&
                    !string.IsNullOrEmpty(entry.Arguments))
                {
                    psi.Arguments = entry.Arguments;
                }

                if (!string.IsNullOrEmpty(entry.WorkingDirectory) && Directory.Exists(entry.WorkingDirectory))
                {
                    psi.WorkingDirectory = entry.WorkingDirectory;
                }
                else if (File.Exists(entry.Target))
                {
                    psi.WorkingDirectory = Path.GetDirectoryName(entry.Target);
                }

                Process.Start(psi);
            }
            catch
            {
            }
        }

        private static bool IsSafeShellAppsTarget(string target)
        {
            if (string.IsNullOrWhiteSpace(target)) return false;
            if (!target.StartsWith("shell:AppsFolder\\", StringComparison.OrdinalIgnoreCase)) return false;
            string aumid = target.Substring("shell:AppsFolder\\".Length);
            if (aumid.Length == 0 || aumid.Length > 260) return false;
            for (int i = 0; i < aumid.Length; i++)
            {
                char c = aumid[i];
                if (c <= 0x20 || c == '"' || c == '\'' || c == '&' || c == '|' || c == ';' || c == '<' || c == '>' || c == '^')
                {
                    return false;
                }
            }
            return true;
        }
    }
}
