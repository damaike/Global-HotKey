using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Xml;
using Microsoft.Win32;
using KeyVoke.Models;
using KeyVoke.Native;

namespace KeyVoke.Services
{
    public static class AppDiscoveryService
    {
        private static readonly string[] IgnoredNameKeywords = new string[]
        {
            "uninstall", "卸载", "readme", "help", "帮助", "documentation",
            "release notes", "website", "manual", "license", "updater"
        };

        public static void DiscoverAsync(Action<List<DiscoverableApp>> onCompleted, bool prepareSearch = true)
        {
            Thread thread = new Thread(delegate()
            {
                List<DiscoverableApp> result = DiscoverAll(prepareSearch);
                if (onCompleted != null)
                {
                    onCompleted(result);
                }
            });
            thread.IsBackground = true;
            thread.SetApartmentState(ApartmentState.STA);
            thread.Start();
        }

        public static List<DiscoverableApp> DiscoverAll(bool prepareSearch = true)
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

            // Icons are requested by realized WPF rows. Imports need only the metadata.
            if (prepareSearch)
            {
                foreach (var app in results)
                    app.SearchTokens = PinyinMatcher.BuildSearchTokens(app.Name);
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
            var linkBuffer = new char[2048];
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
                        ProcessShortcut(lnkPath, results, dedupeKeys, linkBuffer);
                    }
                    catch
                    {
                    }
                }
            }
        }

        private static void ProcessShortcut(string lnkPath, List<DiscoverableApp> results, HashSet<string> dedupeKeys, char[] linkBuffer)
        {
            string name = Path.GetFileNameWithoutExtension(lnkPath);
            if (string.IsNullOrWhiteSpace(name) || ShouldIgnoreName(name)) return;

            ShellLinkInfo info = ShellLinkReader.Read(lnkPath, linkBuffer);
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
                IconIndex = iconIndex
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
                        IconIndex = 0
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
            object folder = null;
            object items = null;
            try
            {
                Type shellType = Type.GetTypeFromProgID("Shell.Application");
                if (shellType == null) return;
                shellObj = Activator.CreateInstance(shellType);

                folder = shellType.InvokeMember("NameSpace", BindingFlags.InvokeMethod, null, shellObj, new object[] { "shell:AppsFolder" });
                if (folder == null) return;

                items = folder.GetType().InvokeMember("Items", BindingFlags.InvokeMethod, null, folder, null);
                if (items == null) return;

                int count = (int)items.GetType().InvokeMember("Count", BindingFlags.GetProperty, null, items, null);
                for (int i = 0; i < count; i++)
                {
                    object item = null;
                    try
                    {
                        item = items.GetType().InvokeMember("Item", BindingFlags.InvokeMethod, null, items, new object[] { i });
                        if (item == null) continue;

                        string path = item.GetType().InvokeMember("Path", BindingFlags.GetProperty, null, item, null) as string;
                        if (string.IsNullOrWhiteSpace(path) || path.IndexOf('\\') >= 0 || path.IndexOf(':') >= 0) continue;

                        bool isPwaAumid = TargetKinds.IsPwaAumid(path);

                        // Only add UWP/Store apps (AUMIDs contain '!') or PWA AUMIDs (e.g. _crx_ or Edge AppX PWA)
                        if (!isPwaAumid && path.IndexOf('!') < 0) continue;
                        string name = item.GetType().InvokeMember("Name", BindingFlags.GetProperty, null, item, null) as string;
                        if (string.IsNullOrWhiteSpace(name) || ShouldIgnoreName(name)) continue;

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

                        string kind;
                        if (isPwaAumid)
                        {
                            kind = path.StartsWith("Chrome", StringComparison.OrdinalIgnoreCase)
                                ? TargetKinds.ChromePwa
                                : TargetKinds.EdgePwa;
                        }
                        else if (TargetKinds.IsSystemUwpAumid(path))
                        {
                            kind = TargetKinds.Uwp;
                        }
                        else
                        {
                            // Third-party MSIX / Microsoft Store desktop apps (e.g. ChatGPT, Spotify, WhatsApp)
                            kind = TargetKinds.StartMenu;
                        }

                        string shellTarget = "shell:AppsFolder\\" + path;
                        var app = new DiscoverableApp
                        {
                            Name = name,
                            Kind = kind,
                            Target = shellTarget,
                            Arguments = string.Empty,
                            WorkingDirectory = string.Empty,
                            AppUserModelId = path,
                            ExecutablePath = string.Empty,
                            IconPath = string.Empty,
                            IconIndex = 0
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
                if (items != null && Marshal.IsComObject(items)) Marshal.ReleaseComObject(items);
                if (folder != null && Marshal.IsComObject(folder)) Marshal.ReleaseComObject(folder);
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
                string expandedPrimary = string.IsNullOrEmpty(primaryPath) ? string.Empty : Environment.ExpandEnvironmentVariables(primaryPath);
                string expandedFallback = string.IsNullOrEmpty(fallbackPath) ? string.Empty : Environment.ExpandEnvironmentVariables(fallbackPath);

                if (expandedPrimary.StartsWith("shell:AppsFolder\\", StringComparison.OrdinalIgnoreCase))
                {
                    return ExtractShellItemIcon(expandedPrimary);
                }

                string pathToUse = expandedPrimary;
                if (string.IsNullOrEmpty(pathToUse) || !File.Exists(pathToUse))
                {
                    pathToUse = expandedFallback;
                }
                if (string.IsNullOrEmpty(pathToUse)) return null;

                if (pathToUse.StartsWith("shell:AppsFolder\\", StringComparison.OrdinalIgnoreCase))
                {
                    return ExtractShellItemIcon(pathToUse);
                }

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

        public static ImageSource ExtractShellItemIcon(string parsingName)
        {
            if (string.IsNullOrEmpty(parsingName)) return null;

            // 1. For AppX / MSIX apps, prefer reading the exact theme-matching PNG asset
            //    (altform-lightunplated on Light mode, altform-unplated on Dark mode) from AppxManifest.xml
            string aumid = parsingName.StartsWith("shell:AppsFolder\\", StringComparison.OrdinalIgnoreCase)
                ? parsingName.Substring("shell:AppsFolder\\".Length)
                : parsingName;
            ImageSource manifestLogo = TryLoadAppxManifestLogo(aumid, ThemeService.IsDark);
            if (manifestLogo != null)
            {
                return manifestLogo;
            }

            // 2. Fallback to Windows Shell IShellItemImageFactory (handles PWAs, resources.pri icons, etc.)
            Win32.IShellItemImageFactory factory = null;
            try
            {
                Guid iid = new Guid("bcc18b79-ba16-442f-80c4-8a59c30c463b");
                int hr = Win32.SHCreateItemFromParsingName(parsingName, IntPtr.Zero, ref iid, out factory);
                if (hr != 0 || factory == null) return null;

                var size = new Win32.SIZE { cx = 48, cy = 48 };
                IntPtr hbm = IntPtr.Zero;

                int[] flagAttempts = new int[] { 0x09, 0x00, 0x04 };
                for (int i = 0; i < flagAttempts.Length; i++)
                {
                    hr = factory.GetImage(size, flagAttempts[i], out hbm);
                    if (hr == 0 && hbm != IntPtr.Zero) break;
                    hbm = IntPtr.Zero;
                }

                if (hbm == IntPtr.Zero) return null;
                try
                {
                    return HBitmapToBitmapSource(hbm, ThemeService.IsDark);
                }
                finally
                {
                    Win32.DeleteObject(hbm);
                }
            }
            catch
            {
                return null;
            }
            finally
            {
                if (factory != null) Marshal.ReleaseComObject(factory);
            }
        }

        private static ImageSource TryLoadAppxManifestLogo(string aumid, bool isDarkTheme)
        {
            try
            {
                if (string.IsNullOrEmpty(aumid)) return null;
                int bang = aumid.IndexOf('!');
                if (bang <= 0) return null;

                string pfn = aumid.Substring(0, bang);
                string appId = aumid.Substring(bang + 1);
                int lastUnderscore = pfn.LastIndexOf('_');
                if (lastUnderscore <= 0) return null;

                string pkgNamePrefix = pfn.Substring(0, lastUnderscore) + "_";
                string pubSuffix = "__" + pfn.Substring(lastUnderscore + 1);

                string pkgRoot = FindAppxPackageRoot(pkgNamePrefix, pubSuffix);
                if (string.IsNullOrEmpty(pkgRoot)) return null;

                string manifestPath = Path.Combine(pkgRoot, "AppxManifest.xml");
                if (!File.Exists(manifestPath)) return null;

                string logoRel = ReadLogoFromAppxManifest(manifestPath, appId);
                if (string.IsNullOrEmpty(logoRel)) return null;

                string bestFile = ResolveBestThemeLogoFile(pkgRoot, logoRel, isDarkTheme);
                if (string.IsNullOrEmpty(bestFile) || !File.Exists(bestFile)) return null;

                using (var fs = new FileStream(bestFile, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
                {
                    var bmp = new BitmapImage();
                    bmp.BeginInit();
                    bmp.CacheOption = BitmapCacheOption.OnLoad;
                    bmp.DecodePixelWidth = 48;
                    bmp.StreamSource = fs;
                    bmp.EndInit();
                    bmp.Freeze();
                    return bmp;
                }
            }
            catch
            {
                return null;
            }
        }

        private static string FindAppxPackageRoot(string pkgNamePrefix, string pubSuffix)
        {
            const string regPath = @"Software\Classes\Local Settings\Software\Microsoft\Windows\CurrentVersion\AppModel\Repository\Packages";
            try
            {
                using (RegistryKey packagesKey = Registry.CurrentUser.OpenSubKey(regPath, false))
                {
                    if (packagesKey == null) return null;
                    string[] subNames = packagesKey.GetSubKeyNames();
                    for (int i = 0; i < subNames.Length; i++)
                    {
                        string name = subNames[i];
                        if (name.StartsWith(pkgNamePrefix, StringComparison.OrdinalIgnoreCase) &&
                            name.EndsWith(pubSuffix, StringComparison.OrdinalIgnoreCase))
                        {
                            using (RegistryKey pkgKey = packagesKey.OpenSubKey(name, false))
                            {
                                if (pkgKey == null) continue;
                                string root = pkgKey.GetValue("PackageRootFolder") as string;
                                if (!string.IsNullOrEmpty(root) && Directory.Exists(root))
                                {
                                    return root;
                                }
                            }
                        }
                    }
                }
            }
            catch
            {
            }
            return null;
        }

        private static string ReadLogoFromAppxManifest(string manifestPath, string appId)
        {
            try
            {
                var doc = new XmlDocument();
                doc.XmlResolver = null;
                doc.Load(manifestPath);

                XmlNodeList apps = doc.GetElementsByTagName("Application");
                for (int i = 0; i < apps.Count; i++)
                {
                    XmlElement appEl = apps[i] as XmlElement;
                    if (appEl == null) continue;
                    string id = appEl.GetAttribute("Id");
                    if (!string.Equals(id, appId, StringComparison.OrdinalIgnoreCase) && apps.Count > 1)
                        continue;

                    for (int c = 0; c < appEl.ChildNodes.Count; c++)
                    {
                        XmlElement child = appEl.ChildNodes[c] as XmlElement;
                        if (child != null && child.LocalName == "VisualElements")
                        {
                            string sq44 = child.GetAttribute("Square44x44Logo");
                            if (!string.IsNullOrEmpty(sq44)) return sq44;
                            string sq150 = child.GetAttribute("Square150x150Logo");
                            if (!string.IsNullOrEmpty(sq150)) return sq150;
                        }
                    }
                }

                XmlNodeList logos = doc.GetElementsByTagName("Logo");
                if (logos.Count > 0 && !string.IsNullOrEmpty(logos[0].InnerText))
                {
                    return logos[0].InnerText.Trim();
                }
            }
            catch
            {
            }
            return null;
        }

        private static string ResolveBestThemeLogoFile(string pkgRoot, string logoRel, bool isDarkTheme)
        {
            string normalized = logoRel.Replace('/', '\\');
            string fullBase = Path.Combine(pkgRoot, normalized);
            string dir = Path.GetDirectoryName(fullBase);
            string stem = Path.GetFileNameWithoutExtension(fullBase);
            string ext = Path.GetExtension(fullBase);
            if (string.IsNullOrEmpty(dir) || !Directory.Exists(dir)) return null;

            string preferredSuffix = isDarkTheme ? "_altform-unplated" : "_altform-lightunplated";
            string fallbackSuffix = isDarkTheme ? "_altform-lightunplated" : "_altform-unplated";
            int[] sizes = new int[] { 48, 64, 44, 32, 60, 72, 80, 96, 256, 40, 36, 30, 24 };

            for (int i = 0; i < sizes.Length; i++)
            {
                string candidate = Path.Combine(dir, stem + ".targetsize-" + sizes[i] + preferredSuffix + ext);
                if (File.Exists(candidate)) return candidate;
            }

            // Try non-unplated targetsize or scale variants before using opposite-theme unplated
            string[] scaleCandidates = new string[]
            {
                Path.Combine(dir, stem + ".scale-200" + ext),
                Path.Combine(dir, stem + ".scale-150" + ext),
                Path.Combine(dir, stem + ".scale-125" + ext),
                Path.Combine(dir, stem + ".scale-100" + ext),
                fullBase
            };
            for (int i = 0; i < scaleCandidates.Length; i++)
            {
                if (File.Exists(scaleCandidates[i])) return scaleCandidates[i];
            }

            for (int i = 0; i < sizes.Length; i++)
            {
                string candidate = Path.Combine(dir, stem + ".targetsize-" + sizes[i] + fallbackSuffix + ext);
                if (File.Exists(candidate)) return candidate;
            }

            return null;
        }

        private static ImageSource HBitmapToBitmapSource(IntPtr hBitmap, bool isDarkTheme)
        {
            Win32.BITMAP bm;
            if (Win32.GetObject(hBitmap, Marshal.SizeOf(typeof(Win32.BITMAP)), out bm) == 0 ||
                bm.bmWidth <= 0 || bm.bmHeight <= 0)
            {
                return null;
            }

            int width = bm.bmWidth;
            int height = bm.bmHeight;
            int stride = width * 4;
            byte[] pixels = new byte[stride * height];

            var bmi = new Win32.BITMAPINFOHEADER
            {
                biSize = (uint)Marshal.SizeOf(typeof(Win32.BITMAPINFOHEADER)),
                biWidth = width,
                biHeight = -height, // top-down DIB
                biPlanes = 1,
                biBitCount = 32,
                biCompression = 0 // BI_RGB
            };

            IntPtr hdc = Win32.GetDC(IntPtr.Zero);
            int lines;
            try
            {
                lines = Win32.GetDIBits(hdc, hBitmap, 0, (uint)height, pixels, ref bmi, 0);
            }
            finally
            {
                Win32.ReleaseDC(IntPtr.Zero, hdc);
            }

            if (lines == 0) return null;

            bool hasAlpha = false;
            int opaqueCount = 0;
            int nearWhiteCount = 0;
            int nearBlackCount = 0;

            for (int i = 0; i < pixels.Length; i += 4)
            {
                byte a = pixels[i + 3];
                if (a != 0) hasAlpha = true;
                if (a > 24)
                {
                    opaqueCount++;
                    // Un-premultiply roughly to inspect true color brightness
                    int r = (pixels[i + 2] * 255) / a;
                    int g = (pixels[i + 1] * 255) / a;
                    int b = (pixels[i] * 255) / a;
                    if (r > 215 && g > 215 && b > 215) nearWhiteCount++;
                    if (r < 40 && g < 40 && b < 40) nearBlackCount++;
                }
            }

            // Adapt pure monochrome white icons on Light theme (or pure black icons on Dark theme)
            // so they never become invisible against the card surface
            if (hasAlpha && opaqueCount > 0)
            {
                if (!isDarkTheme && (nearWhiteCount * 100 / opaqueCount) >= 92)
                {
                    RecolorPremultipliedPixels(pixels, 30, 41, 59); // Dark slate #1E293B
                }
                else if (isDarkTheme && (nearBlackCount * 100 / opaqueCount) >= 92)
                {
                    RecolorPremultipliedPixels(pixels, 241, 245, 249); // Light slate #F1F5F9
                }
            }

            PixelFormat format = hasAlpha ? PixelFormats.Pbgra32 : PixelFormats.Bgr32;
            BitmapSource src = BitmapSource.Create(width, height, 96, 96, format, null, pixels, stride);
            src.Freeze();
            return src;
        }

        private static void RecolorPremultipliedPixels(byte[] pixels, byte targetR, byte targetG, byte targetB)
        {
            for (int i = 0; i < pixels.Length; i += 4)
            {
                byte a = pixels[i + 3];
                if (a == 0) continue;
                pixels[i] = (byte)((targetB * a) / 255);
                pixels[i + 1] = (byte)((targetG * a) / 255);
                pixels[i + 2] = (byte)((targetR * a) / 255);
            }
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
