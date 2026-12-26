using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using GlobalHotkey.Models;
using GlobalHotkey.Native;

namespace GlobalHotkey.Services
{
    public static class AppDiscoveryService
    {
        private static readonly string[] IgnoredNameKeywords = new string[]
        {
            "uninstall", "卸载", "readme", "help", "帮助", "documentation",
            "release notes", "website", "manual", "license", "updater"
        };

        public static void DiscoverAsync(Action<List<DiscoverableApp>> onCompleted)
        {
            Thread thread = new Thread(delegate()
            {
                List<DiscoverableApp> result = DiscoverAll();
                if (onCompleted != null)
                {
                    onCompleted(result);
                }
            });
            thread.IsBackground = true;
            thread.SetApartmentState(ApartmentState.STA);
            thread.Start();
        }

        public static List<DiscoverableApp> DiscoverAll()
        {
            var results = new List<DiscoverableApp>();
            var dedupeKeys = new HashSet<string>(StringComparer.OrdinalIgnoreCase);

            // 1. Scan Start Menu (user + common) - includes desktop apps and Edge/Chrome PWA shortcuts
            string userStart = Environment.GetFolderPath(Environment.SpecialFolder.Programs);
            string commonStart = Environment.GetFolderPath(Environment.SpecialFolder.CommonPrograms);

            ScanStartMenuFolder(userStart, results, dedupeKeys);
            ScanStartMenuFolder(commonStart, results, dedupeKeys);

            // 2. Scan Edge & Chrome local Web Applications folders (catches PWAs without Start Menu .lnk)
            ScanChromiumWebApps(
                Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"Microsoft\Edge\User Data"),
                TargetKinds.EdgePwa,
                "msedge_proxy.exe",
                "msedge.exe",
                "MSEdge",
                results,
                dedupeKeys);

            ScanChromiumWebApps(
                Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"Google\Chrome\User Data"),
                TargetKinds.ChromePwa,
                "chrome_proxy.exe",
                "chrome.exe",
                "Chrome",
                results,
                dedupeKeys);

            // 3. Scan shell:AppsFolder for UWP / Microsoft Store apps
            ScanAppsFolderUwp(results, dedupeKeys);

            // Precompute search tokens and sort cleanly
            for (int i = 0; i < results.Count; i++)
            {
                results[i].SearchTokens = PinyinMatcher.BuildSearchTokens(results[i].Name);
            }

            results.Sort(delegate(DiscoverableApp a, DiscoverableApp b)
            {
                return string.Compare(a.Name, b.Name, StringComparison.CurrentCultureIgnoreCase);
            });

            return results;
        }

        private static void ScanStartMenuFolder(string rootDir, List<DiscoverableApp> results, HashSet<string> dedupeKeys)
        {
            if (string.IsNullOrEmpty(rootDir) || !Directory.Exists(rootDir)) return;

            var stack = new Stack<string>();
            stack.Push(rootDir);

            while (stack.Count > 0)
            {
                string dir = stack.Pop();
                string[] subDirs = null;
                string[] files = null;
                try
                {
                    subDirs = Directory.GetDirectories(dir);
                    files = Directory.GetFiles(dir, "*.lnk");
                }
                catch
                {
                    continue;
                }

                if (subDirs != null)
                {
                    for (int i = 0; i < subDirs.Length; i++)
                    {
                        stack.Push(subDirs[i]);
                    }
                }

                if (files == null) continue;
                for (int i = 0; i < files.Length; i++)
                {
                    string lnkPath = files[i];
                    try
                    {
                        ProcessShortcut(lnkPath, results, dedupeKeys);
                    }
                    catch
                    {
                    }
                }
            }
        }

        private static void ProcessShortcut(string lnkPath, List<DiscoverableApp> results, HashSet<string> dedupeKeys)
        {
            string name = Path.GetFileNameWithoutExtension(lnkPath);
            if (string.IsNullOrWhiteSpace(name) || ShouldIgnoreName(name)) return;

            ShellLinkInfo info = ShellLinkReader.Read(lnkPath);
            if (info == null) return;

            string targetPath = info.TargetPath ?? string.Empty;
            string args = info.Arguments ?? string.Empty;
            string aumid = info.AppUserModelId ?? string.Empty;

            if (string.IsNullOrEmpty(targetPath) && string.IsNullOrEmpty(aumid)) return;

            // Ignore non-app shortcuts like .url / .chm / .txt / .pdf inside start menu
            if (!string.IsNullOrEmpty(targetPath))
            {
                string ext = Path.GetExtension(targetPath).ToLowerInvariant();
                if (ext == ".chm" || ext == ".hlp" || ext == ".txt" || ext == ".pdf" || ext == ".url" || ext == ".html" || ext == ".htm")
                {
                    return;
                }
            }

            string kind = DetectKind(targetPath, args, aumid);
            string exeName = string.IsNullOrEmpty(targetPath) ? string.Empty : Path.GetFileName(targetPath);

            // Ignore uninstallers by exe name
            if (!string.IsNullOrEmpty(exeName) &&
                (exeName.IndexOf("unins", StringComparison.OrdinalIgnoreCase) >= 0 ||
                 exeName.IndexOf("uninst", StringComparison.OrdinalIgnoreCase) >= 0))
            {
                return;
            }

            string appId = ExtractChromiumAppId(args);
            if (string.IsNullOrEmpty(aumid) && !string.IsNullOrEmpty(appId))
            {
                if (kind == TargetKinds.EdgePwa) aumid = "MSEdge._crx_" + appId;
                else if (kind == TargetKinds.ChromePwa) aumid = "Chrome._crx_" + appId;
            }

            string dedupeKey = !string.IsNullOrEmpty(appId)
                ? (kind + ":" + appId)
                : (!string.IsNullOrEmpty(aumid) ? ("aumid:" + aumid) : ("name:" + kind + ":" + name));

            if (!dedupeKeys.Add(dedupeKey)) return;

            string iconPath = !string.IsNullOrEmpty(info.IconLocation) ? info.IconLocation : lnkPath;
            int iconIndex = !string.IsNullOrEmpty(info.IconLocation) ? info.IconIndex : 0;

            var app = new DiscoverableApp
            {
                Name = name,
                Kind = kind,
                Target = lnkPath,
                Arguments = args,
                WorkingDirectory = info.WorkingDirectory ?? string.Empty,
                AppUserModelId = aumid,
                ExecutablePath = targetPath,
                IconPath = iconPath,
                IconIndex = iconIndex,
                Icon = ExtractIconSource(iconPath, iconIndex, lnkPath)
            };
            results.Add(app);
        }

        private static void ScanChromiumWebApps(
            string userDataDir,
            string kind,
            string proxyExeName,
            string mainExeName,
            string aumidPrefix,
            List<DiscoverableApp> results,
            HashSet<string> dedupeKeys)
        {
            if (string.IsNullOrEmpty(userDataDir) || !Directory.Exists(userDataDir)) return;

            string proxyPath = FindBrowserExecutable(proxyExeName, kind == TargetKinds.EdgePwa);
            if (string.IsNullOrEmpty(proxyPath))
            {
                proxyPath = FindBrowserExecutable(mainExeName, kind == TargetKinds.EdgePwa);
            }
            if (string.IsNullOrEmpty(proxyPath)) return;

            string[] profileDirs;
            try
            {
                profileDirs = Directory.GetDirectories(userDataDir);
            }
            catch
            {
                return;
            }

            for (int p = 0; p < profileDirs.Length; p++)
            {
                string profileDir = profileDirs[p];
                string profileName = Path.GetFileName(profileDir);
                string webAppsDir = Path.Combine(profileDir, "Web Applications");
                if (!Directory.Exists(webAppsDir)) continue;

                string[] crxDirs;
                try
                {
                    crxDirs = Directory.GetDirectories(webAppsDir, "_crx_*");
                }
                catch
                {
                    continue;
                }

                for (int c = 0; c < crxDirs.Length; c++)
                {
                    string crxDir = crxDirs[c];
                    string folderName = Path.GetFileName(crxDir);
                    if (folderName.Length <= 5) continue;
                    string appId = folderName.Substring(5);

                    string dedupeKey = kind + ":" + appId;
                    if (dedupeKeys.Contains(dedupeKey)) continue;

                    string[] icoFiles = null;
                    try
                    {
                        icoFiles = Directory.GetFiles(crxDir, "*.ico");
                    }
                    catch
                    {
                        continue;
                    }

                    if (icoFiles == null || icoFiles.Length == 0) continue;

                    string icoPath = icoFiles[0];
                    string appName = Path.GetFileNameWithoutExtension(icoPath);
                    if (string.IsNullOrWhiteSpace(appName)) continue;

                    dedupeKeys.Add(dedupeKey);

                    string args = string.Format("--profile-directory=\"{0}\" --app-id={1}", profileName, appId);
                    string aumid = aumidPrefix + "._crx_" + appId;

                    var app = new DiscoverableApp
                    {
                        Name = appName,
                        Kind = kind,
                        Target = proxyPath,
                        Arguments = args,
                        WorkingDirectory = Path.GetDirectoryName(proxyPath),
                        AppUserModelId = aumid,
                        ExecutablePath = proxyPath,
                        IconPath = icoPath,
                        IconIndex = 0,
                        Icon = ExtractIconSource(icoPath, 0, proxyPath)
                    };
                    results.Add(app);
                }
            }
        }

        private static string FindBrowserExecutable(string exeName, bool isEdge)
        {
            string[] roots = new string[]
            {
                Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),
                Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86),
                Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData)
            };

            string rel = isEdge ? @"Microsoft\Edge\Application\" : @"Google\Chrome\Application\";
            for (int i = 0; i < roots.Length; i++)
            {
                if (string.IsNullOrEmpty(roots[i])) continue;
                string candidate = Path.Combine(roots[i], rel + exeName);
                if (File.Exists(candidate)) return candidate;
            }
            return null;
        }

        private static void ScanAppsFolderUwp(List<DiscoverableApp> results, HashSet<string> dedupeKeys)
        {
            // Build lookup of already-discovered PWAs by name so we don't duplicate them as UWP
            var existingPwaByName = new Dictionary<string, DiscoverableApp>(StringComparer.OrdinalIgnoreCase);
            for (int i = 0; i < results.Count; i++)
            {
                if (results[i].Kind == TargetKinds.EdgePwa || results[i].Kind == TargetKinds.ChromePwa)
                {
                    if (!existingPwaByName.ContainsKey(results[i].Name))
                    {
                        existingPwaByName[results[i].Name] = results[i];
                    }
                }
            }

            object shellObj = null;
            try
            {
                Type shellType = Type.GetTypeFromProgID("Shell.Application");
                if (shellType == null) return;
                shellObj = Activator.CreateInstance(shellType);

                object folder = shellType.InvokeMember("NameSpace", BindingFlags.InvokeMethod, null, shellObj, new object[] { "shell:AppsFolder" });
                if (folder == null) return;

                object items = folder.GetType().InvokeMember("Items", BindingFlags.InvokeMethod, null, folder, null);
                if (items == null) return;

                int count = (int)items.GetType().InvokeMember("Count", BindingFlags.GetProperty, null, items, null);
                for (int i = 0; i < count; i++)
                {
                    object item = null;
                    try
                    {
                        item = items.GetType().InvokeMember("Item", BindingFlags.InvokeMethod, null, items, new object[] { i });
                        if (item == null) continue;

                        string name = item.GetType().InvokeMember("Name", BindingFlags.GetProperty, null, item, null) as string;
                        string path = item.GetType().InvokeMember("Path", BindingFlags.GetProperty, null, item, null) as string;

                        if (string.IsNullOrWhiteSpace(name) || string.IsNullOrWhiteSpace(path)) continue;
                        if (ShouldIgnoreName(name)) continue;

                        bool isPwaAumid = TargetKinds.IsPwaAumid(path);

                        // Only add UWP/Store apps (AUMIDs contain '!') or PWA AUMIDs (e.g. _crx_ or Edge AppX PWA)
                        if (!isPwaAumid && (path.IndexOf('!') < 0 || path.IndexOf('\\') >= 0 || path.IndexOf(':') >= 0)) continue;
                        if (path.IndexOf('\\') >= 0 || path.IndexOf(':') >= 0) continue;

                        // If already discovered as a Start Menu / Web Applications PWA with the same name, skip duplicate
                        DiscoverableApp existingPwa;
                        if (existingPwaByName.TryGetValue(name, out existingPwa))
                        {
                            if (string.IsNullOrEmpty(existingPwa.AppUserModelId))
                            {
                                existingPwa.AppUserModelId = path;
                            }
                            continue;
                        }

                        if (!dedupeKeys.Add("aumid:" + path)) continue;
                        if (!dedupeKeys.Add("name:appsfolder:" + name)) continue;

                        string kind = TargetKinds.Uwp;
                        if (isPwaAumid)
                        {
                            kind = path.StartsWith("Chrome", StringComparison.OrdinalIgnoreCase)
                                ? TargetKinds.ChromePwa
                                : TargetKinds.EdgePwa;
                        }

                        var app = new DiscoverableApp
                        {
                            Name = name,
                            Kind = kind,
                            Target = "shell:AppsFolder\\" + path,
                            Arguments = string.Empty,
                            WorkingDirectory = string.Empty,
                            AppUserModelId = path,
                            ExecutablePath = string.Empty,
                            IconPath = string.Empty,
                            IconIndex = 0,
                            Icon = null
                        };
                        results.Add(app);
                    }
                    catch
                    {
                    }
                    finally
                    {
                        if (item != null && Marshal.IsComObject(item)) Marshal.ReleaseComObject(item);
                    }
                }
            }
            catch
            {
            }
            finally
            {
                if (shellObj != null && Marshal.IsComObject(shellObj)) Marshal.ReleaseComObject(shellObj);
            }
        }

        private static string DetectKind(string targetPath, string args, string aumid)
        {
            string lowerTarget = (targetPath ?? string.Empty).ToLowerInvariant();
            string lowerArgs = (args ?? string.Empty).ToLowerInvariant();
            string lowerAumid = (aumid ?? string.Empty).ToLowerInvariant();

            bool hasAppFlag = lowerArgs.IndexOf("--app-id=") >= 0 || lowerArgs.IndexOf("--app=") >= 0;

            if (lowerTarget.EndsWith("msedge_proxy.exe") ||
                (lowerTarget.EndsWith("msedge.exe") && hasAppFlag) ||
                (lowerAumid.IndexOf("msedge") >= 0 && lowerAumid.IndexOf("_crx_") >= 0))
            {
                return TargetKinds.EdgePwa;
            }

            if (lowerTarget.EndsWith("chrome_proxy.exe") ||
                (lowerTarget.EndsWith("chrome.exe") && hasAppFlag) ||
                (lowerAumid.IndexOf("chrome") >= 0 && lowerAumid.IndexOf("_crx_") >= 0))
            {
                return TargetKinds.ChromePwa;
            }

            if (TargetKinds.IsPwaAumid(aumid))
            {
                return lowerAumid.StartsWith("chrome") ? TargetKinds.ChromePwa : TargetKinds.EdgePwa;
            }

            return TargetKinds.StartMenu;
        }

        public static string ExtractChromiumAppId(string args)
        {
            if (string.IsNullOrEmpty(args)) return null;
            int idx = args.IndexOf("--app-id=", StringComparison.OrdinalIgnoreCase);
            if (idx < 0) return null;
            int start = idx + 9;
            if (start >= args.Length) return null;
            int end = start;
            while (end < args.Length && !char.IsWhiteSpace(args[end]) && args[end] != '"')
            {
                end++;
            }
            return end > start ? args.Substring(start, end - start) : null;
        }

        private static bool ShouldIgnoreName(string name)
        {
            for (int i = 0; i < IgnoredNameKeywords.Length; i++)
            {
                if (name.IndexOf(IgnoredNameKeywords[i], StringComparison.OrdinalIgnoreCase) >= 0)
                {
                    return true;
                }
            }
            return false;
        }

        public static ImageSource ExtractIconSource(string primaryPath, int iconIndex, string fallbackPath)
        {
            try
            {
                string pathToUse = primaryPath;
                if (string.IsNullOrEmpty(pathToUse) || !File.Exists(pathToUse))
                {
                    pathToUse = fallbackPath;
                }
                if (string.IsNullOrEmpty(pathToUse)) return null;

                // Direct .ico file -> load cleanly with BitmapDecoder
                if (pathToUse.EndsWith(".ico", StringComparison.OrdinalIgnoreCase) && File.Exists(pathToUse))
                {
                    using (var fs = new FileStream(pathToUse, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
                    {
                        var decoder = BitmapDecoder.Create(fs, BitmapCreateOptions.None, BitmapCacheOption.OnLoad);
                        if (decoder.Frames.Count > 0)
                        {
                            BitmapFrame best = decoder.Frames[0];
                            for (int i = 1; i < decoder.Frames.Count; i++)
                            {
                                if (decoder.Frames[i].PixelWidth >= 32 && decoder.Frames[i].PixelWidth <= 64)
                                {
                                    best = decoder.Frames[i];
                                    break;
                                }
                            }
                            best.Freeze();
                            return best;
                        }
                    }
                }

                // Extract via ExtractIconEx when an explicit icon index or exe/dll is provided
                if ((iconIndex != 0 || pathToUse.EndsWith(".exe", StringComparison.OrdinalIgnoreCase) || pathToUse.EndsWith(".dll", StringComparison.OrdinalIgnoreCase))
                    && File.Exists(pathToUse))
                {
                    IntPtr[] largeIcons = new IntPtr[1];
                    uint count = Win32.ExtractIconEx(pathToUse, iconIndex, largeIcons, null, 1);
                    if (count > 0 && largeIcons[0] != IntPtr.Zero)
                    {
                        try
                        {
                            return HIconToBitmapSource(largeIcons[0]);
                        }
                        finally
                        {
                            Win32.DestroyIcon(largeIcons[0]);
                        }
                    }
                }

                // General file / .lnk icon via SHGetFileInfo
                Win32.SHFILEINFO shfi = new Win32.SHFILEINFO();
                uint flags = Win32.SHGFI_ICON | Win32.SHGFI_LARGEICON;
                if (!File.Exists(pathToUse) && !Directory.Exists(pathToUse))
                {
                    flags |= Win32.SHGFI_USEFILEATTRIBUTES;
                }

                IntPtr res = Win32.SHGetFileInfo(pathToUse, Win32.FILE_ATTRIBUTE_NORMAL, ref shfi, (uint)Marshal.SizeOf(shfi), flags);
                if (res != IntPtr.Zero && shfi.hIcon != IntPtr.Zero)
                {
                    try
                    {
                        return HIconToBitmapSource(shfi.hIcon);
                    }
                    finally
                    {
                        Win32.DestroyIcon(shfi.hIcon);
                    }
                }
            }
            catch
            {
            }
            return null;
        }

        private static ImageSource HIconToBitmapSource(IntPtr hIcon)
        {
            BitmapSource src = Imaging.CreateBitmapSourceFromHIcon(
                hIcon,
                Int32Rect.Empty,
                BitmapSizeOptions.FromWidthAndHeight(32, 32));
            src.Freeze();
            return src;
        }
    }
}
