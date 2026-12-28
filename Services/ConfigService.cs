using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.Serialization.Json;
using System.Text;
using KeyVoke.Models;
using KeyVoke.Native;

namespace KeyVoke.Services
{
    public class YamlImportSummary
    {
        public int BuiltInUpdated;
        public int CustomMatched;
        public List<string> UnmatchedApps;
        public bool? StartWithWindows;

        public YamlImportSummary()
        {
            UnmatchedApps = new List<string>();
        }
    }

    public static class ConfigService
    {
        public static string ConfigFilePath
        {
            get
            {
                if (Win32.IsPackagedApp)
                {
                    string localAppData = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
                    return Path.Combine(Path.Combine(localAppData, "KeyVoke"), "config.json");
                }
                string dir = AppDomain.CurrentDomain.BaseDirectory;
                return Path.Combine(dir, "config.json");
            }
        }

        public static AppConfig Load()
        {
            try
            {
                string path = ConfigFilePath;
                if (!File.Exists(path))
                {
                    AppConfig defaults = AppConfig.CreateDefault();
                    Save(defaults);
                    return defaults;
                }

                byte[] bytes = File.ReadAllBytes(path);
                var serializer = new DataContractJsonSerializer(typeof(AppConfig));
                using (var ms = new MemoryStream(bytes))
                {
                    var cfg = serializer.ReadObject(ms) as AppConfig;
                    if (cfg == null) cfg = AppConfig.CreateDefault();
                    cfg.EnsureBuiltInDefaults();
                    return cfg;
                }
            }
            catch
            {
                try
                {
                    string path = ConfigFilePath;
                    if (File.Exists(path))
                    {
                        File.Copy(path, path + ".bak", true);
                    }
                }
                catch
                {
                }
                AppConfig fallback = AppConfig.CreateDefault();
                return fallback;
            }
        }

        public static bool Save(AppConfig config)
        {
            string ignored;
            return Save(config, out ignored);
        }

        public static bool Save(AppConfig config, out string errorMessage)
        {
            errorMessage = null;
            if (config == null) return false;
            string path = ConfigFilePath;
            string tmp = path + ".tmp";
            try
            {
                string dir = Path.GetDirectoryName(path);
                if (!string.IsNullOrEmpty(dir) && !Directory.Exists(dir))
                {
                    Directory.CreateDirectory(dir);
                }
                config.EnsureBuiltInDefaults();
                var serializer = new DataContractJsonSerializer(typeof(AppConfig));
                string rawJson;
                using (var ms = new MemoryStream())
                {
                    serializer.WriteObject(ms, config);
                    rawJson = Encoding.UTF8.GetString(ms.ToArray());
                }

                string pretty = PrettyPrintJson(rawJson);
                File.WriteAllText(tmp, pretty, new UTF8Encoding(false));
                if (File.Exists(path))
                {
                    File.Replace(tmp, path, null);
                }
                else
                {
                    File.Move(tmp, path);
                }
                return true;
            }
            catch (Exception ex)
            {
                errorMessage = ex.Message;
                try { if (File.Exists(tmp)) File.Delete(tmp); } catch { }
                return false;
            }
        }

        private static string PrettyPrintJson(string json)
        {
            var sb = new StringBuilder(json.Length * 2);
            bool inString = false;
            bool escaped = false;
            int indent = 0;

            for (int i = 0; i < json.Length; i++)
            {
                char ch = json[i];
                if (inString)
                {
                    sb.Append(ch);
                    if (escaped)
                    {
                        escaped = false;
                    }
                    else if (ch == '\\')
                    {
                        escaped = true;
                    }
                    else if (ch == '"')
                    {
                        inString = false;
                    }
                    continue;
                }

                switch (ch)
                {
                    case '"':
                        inString = true;
                        sb.Append(ch);
                        break;
                    case '{':
                    case '[':
                        sb.Append(ch);
                        if (i + 1 < json.Length && json[i + 1] != '}' && json[i + 1] != ']')
                        {
                            indent++;
                            sb.AppendLine();
                            AppendIndent(sb, indent);
                        }
                        break;
                    case '}':
                    case ']':
                        if (i > 0 && json[i - 1] != '{' && json[i - 1] != '[')
                        {
                            indent--;
                            sb.AppendLine();
                            AppendIndent(sb, indent);
                        }
                        sb.Append(ch);
                        break;
                    case ',':
                        sb.Append(ch);
                        sb.AppendLine();
                        AppendIndent(sb, indent);
                        break;
                    case ':':
                        sb.Append(": ");
                        break;
                    default:
                        if (!char.IsWhiteSpace(ch))
                        {
                            sb.Append(ch);
                        }
                        break;
                }
            }
            return sb.ToString();
        }

        private static void AppendIndent(StringBuilder sb, int level)
        {
            for (int i = 0; i < level; i++)
            {
                sb.Append("  ");
            }
        }

        public static string ExportToYamlString(AppConfig config, bool startWithWindows)
        {
            if (config == null) config = AppConfig.CreateDefault();
            config.EnsureBuiltInDefaults();

            var sb = new StringBuilder();
            sb.AppendLine("# 热键宝 (KeyVoke) 配置文件");
            sb.AppendLine("show_volume_osd: " + (config.ShowVolumeOsd ? "true" : "false"));
            sb.AppendLine("start_minimized_to_tray: " + (config.StartMinimizedToTray ? "true" : "false"));
            sb.AppendLine("start_with_windows: " + (startWithWindows ? "true" : "false"));
            sb.AppendLine();

            sb.AppendLine("built_in_actions:");
            for (int i = 0; i < config.BuiltInActions.Count; i++)
            {
                BuiltInActionConfig act = config.BuiltInActions[i];
                sb.AppendLine("  - action_id: " + YamlScalar(act.ActionId));
                sb.AppendLine("    title: " + YamlScalar(AppConfig.GetBuiltInTitle(act.ActionId)));
                sb.AppendLine("    enabled: " + (act.Enabled ? "true" : "false"));
                sb.AppendLine("    hotkey: " + YamlScalar(act.Hotkey != null ? act.Hotkey.DisplayText : ""));
            }

            sb.AppendLine();
            if (config.CustomHotkeys == null || config.CustomHotkeys.Count == 0)
            {
                sb.AppendLine("custom_hotkeys: []");
            }
            else
            {
                sb.AppendLine("custom_hotkeys:");
                for (int i = 0; i < config.CustomHotkeys.Count; i++)
                {
                    CustomHotkeyEntry entry = config.CustomHotkeys[i];
                    sb.AppendLine("  - name: " + YamlScalar(entry.Name));
                    sb.AppendLine("    kind: " + YamlScalar(TargetKinds.GetDisplayLabel(entry.Kind)));
                    sb.AppendLine("    enabled: " + (entry.Enabled ? "true" : "false"));
                    sb.AppendLine("    hotkey: " + YamlScalar(entry.Hotkey != null ? entry.Hotkey.DisplayText : ""));
                    if (entry.Kind == TargetKinds.File && !string.IsNullOrEmpty(entry.Target))
                    {
                        sb.AppendLine("    target: " + YamlScalar(entry.Target));
                    }
                }
            }

            return sb.ToString();
        }

        public static void ExportToYamlFile(AppConfig config, bool startWithWindows, string filePath)
        {
            string yaml = ExportToYamlString(config, startWithWindows);
            File.WriteAllText(filePath, yaml, new UTF8Encoding(false));
        }

        private static string YamlScalar(string value)
        {
            if (string.IsNullOrEmpty(value)) return "\"\"";

            bool needsQuotes = false;
            if (char.IsWhiteSpace(value[0]) || char.IsWhiteSpace(value[value.Length - 1]))
            {
                needsQuotes = true;
            }
            else if (value == "true" || value == "false" || value == "null" || value == "~")
            {
                needsQuotes = true;
            }
            else
            {
                for (int i = 0; i < value.Length; i++)
                {
                    char c = value[i];
                    if (c == ':' || c == '#' || c == '"' || c == '\'' || c == '\\' ||
                        c == '\r' || c == '\n' || c == '\t' ||
                        c == '[' || c == ']' || c == '{' || c == '}' ||
                        c == ',' || c == '&' || c == '*' || c == '!' ||
                        c == '|' || c == '>' || c == '%' || c == '@' || c == '`')
                    {
                        needsQuotes = true;
                        break;
                    }
                }
            }

            if (!needsQuotes) return value;

            var sb = new StringBuilder(value.Length + 8);
            sb.Append('"');
            for (int i = 0; i < value.Length; i++)
            {
                char c = value[i];
                if (c == '\\') sb.Append("\\\\");
                else if (c == '"') sb.Append("\\\"");
                else if (c == '\r') sb.Append("\\r");
                else if (c == '\n') sb.Append("\\n");
                else if (c == '\t') sb.Append("\\t");
                else sb.Append(c);
            }
            sb.Append('"');
            return sb.ToString();
        }

        private class ParsedYamlDoc
        {
            public bool? ShowVolumeOsd;
            public bool? StartMinimizedToTray;
            public bool? StartWithWindows;
            public List<YamlItem> BuiltInActions = new List<YamlItem>();
            public List<YamlItem> CustomHotkeys = new List<YamlItem>();
        }

        private sealed class YamlItem
        {
            public string ActionId, Name, Kind, Hotkey, Target, Enabled;

            public void Set(string key, string value)
            {
                if (key.Equals("action_id", StringComparison.OrdinalIgnoreCase)) ActionId = value;
                else if (key.Equals("name", StringComparison.OrdinalIgnoreCase)) Name = value;
                else if (key.Equals("kind", StringComparison.OrdinalIgnoreCase)) Kind = value;
                else if (key.Equals("hotkey", StringComparison.OrdinalIgnoreCase)) Hotkey = value;
                else if (key.Equals("target", StringComparison.OrdinalIgnoreCase)) Target = value;
                else if (key.Equals("enabled", StringComparison.OrdinalIgnoreCase)) Enabled = value;
            }
        }

        private const long MaxYamlFileBytes = 2 * 1024 * 1024; // 2 MB

        public static YamlImportSummary ImportFromYamlFile(string filePath, AppConfig targetConfig, List<DiscoverableApp> discoveredApps)
        {
            var fi = new FileInfo(filePath);
            if (!fi.Exists) throw new FileNotFoundException("找不到指定的 YAML 配置文件。", filePath);
            if (fi.Length > MaxYamlFileBytes)
            {
                throw new InvalidOperationException("YAML 配置文件过大（超过 2 MB），已拒绝导入。");
            }

            string[] lines = File.ReadAllLines(filePath, Encoding.UTF8);
            ParsedYamlDoc doc = ParseYamlLines(lines);
            var summary = new YamlImportSummary();

            if (targetConfig == null) return summary;
            targetConfig.EnsureBuiltInDefaults();

            if (doc.ShowVolumeOsd.HasValue)
            {
                targetConfig.ShowVolumeOsd = doc.ShowVolumeOsd.Value;
            }
            if (doc.StartMinimizedToTray.HasValue)
            {
                targetConfig.StartMinimizedToTray = doc.StartMinimizedToTray.Value;
            }
            summary.StartWithWindows = doc.StartWithWindows;

            // 1. Apply built-in actions
            for (int i = 0; i < doc.BuiltInActions.Count; i++)
            {
                var item = doc.BuiltInActions[i];
                string actionId = item.ActionId;
                if (string.IsNullOrEmpty(actionId)) continue;

                BuiltInActionConfig existing = null;
                for (int j = 0; j < targetConfig.BuiltInActions.Count; j++)
                {
                    if (string.Equals(targetConfig.BuiltInActions[j].ActionId, actionId, StringComparison.OrdinalIgnoreCase))
                    {
                        existing = targetConfig.BuiltInActions[j];
                        break;
                    }
                }
                if (existing == null) continue;

                bool enabledVal;
                if (TryParseBool(item.Enabled, out enabledVal))
                {
                    existing.Enabled = enabledVal;
                }

                HotkeyBinding parsedHk;
                if (HotkeyBinding.TryParse(item.Hotkey, out parsedHk))
                {
                    existing.Hotkey = parsedHk;
                }
                summary.BuiltInUpdated++;
            }

            // 2. Resolve custom hotkeys against apps discovered on THIS computer
            var existingCustomByName = new Dictionary<string, CustomHotkeyEntry>(StringComparer.OrdinalIgnoreCase);
            for (int i = 0; i < targetConfig.CustomHotkeys.Count; i++)
            {
                CustomHotkeyEntry c = targetConfig.CustomHotkeys[i];
                if (c != null && !string.IsNullOrEmpty(c.Name) && !existingCustomByName.ContainsKey(c.Name))
                {
                    existingCustomByName[c.Name] = c;
                }
            }

            if (doc.CustomHotkeys.Count > 0 || HasSection(lines, "custom_hotkeys:"))
            {
                var importedEntries = new List<CustomHotkeyEntry>(doc.CustomHotkeys.Count);
                AppNameIndex index = null;

                for (int i = 0; i < doc.CustomHotkeys.Count; i++)
                {
                    var item = doc.CustomHotkeys[i];
                    string name = item.Name;
                    string kindLabel = item.Kind;
                    string targetPath = item.Target;

                    if (string.IsNullOrWhiteSpace(name)) continue;

                    HotkeyBinding binding;
                    HotkeyBinding.TryParse(item.Hotkey, out binding);

                    bool enabled = true;
                    bool parsedEnabled;
                    if (TryParseBool(item.Enabled, out parsedEnabled))
                    {
                        enabled = parsedEnabled;
                    }

                    bool isFile = string.Equals(kindLabel, "文件", StringComparison.OrdinalIgnoreCase) ||
                                  string.Equals(kindLabel, TargetKinds.File, StringComparison.OrdinalIgnoreCase);

                    if (isFile)
                    {
                        if (string.IsNullOrEmpty(targetPath))
                        {
                            summary.UnmatchedApps.Add(name + " (缺少文件路径)");
                            continue;
                        }
                        if (!IsSafeLocalFilePath(targetPath))
                        {
                            summary.UnmatchedApps.Add(name + " (已拦截非本地安全路径)");
                            continue;
                        }

                        importedEntries.Add(new CustomHotkeyEntry
                        {
                            Name = name,
                            Kind = TargetKinds.File,
                            Target = targetPath,
                            WorkingDirectory = File.Exists(targetPath) ? Path.GetDirectoryName(targetPath) : string.Empty,
                            ExecutablePath = targetPath.EndsWith(".exe", StringComparison.OrdinalIgnoreCase) ? targetPath : string.Empty,
                            IconPath = targetPath,
                            Enabled = enabled,
                            Hotkey = binding
                        });
                        summary.CustomMatched++;
                        continue;
                    }

                    if (index == null) index = new AppNameIndex(discoveredApps);
                    DiscoverableApp matched = index.Find(name, kindLabel);
                    if (matched != null)
                    {
                        importedEntries.Add(new CustomHotkeyEntry
                        {
                            Name = name,
                            Kind = matched.Kind,
                            Target = matched.Target,
                            Arguments = matched.Arguments,
                            WorkingDirectory = matched.WorkingDirectory,
                            AppUserModelId = matched.AppUserModelId,
                            ExecutablePath = matched.ExecutablePath,
                            IconPath = matched.IconPath,
                            IconIndex = matched.IconIndex,
                            Enabled = enabled,
                            Hotkey = binding
                        });
                        summary.CustomMatched++;
                    }
                    else
                    {
                        // Fallback: reuse existing local entry with the same name if already configured on this PC
                        CustomHotkeyEntry prev;
                        if (existingCustomByName.TryGetValue(name, out prev) && !string.IsNullOrEmpty(prev.Target))
                        {
                            CustomHotkeyEntry reused = prev.Clone();
                            reused.Enabled = enabled;
                            reused.Hotkey = binding;
                            importedEntries.Add(reused);
                            summary.CustomMatched++;
                        }
                        else
                        {
                            summary.UnmatchedApps.Add(name);
                        }
                    }
                }

                targetConfig.CustomHotkeys = importedEntries;
            }

            return summary;
        }

        // Build once for the whole import. Preserve discovery order for duplicate names.
        private sealed class AppNameIndex
        {
            private struct Matches
            {
                public DiscoverableApp First;
                public DiscoverableApp FirstPwa;
            }

            private readonly Dictionary<string, Matches> _exact;
            private readonly Dictionary<string, Matches> _normalized;

            public AppNameIndex(List<DiscoverableApp> apps)
            {
                int count = apps == null ? 0 : apps.Count;
                _exact = new Dictionary<string, Matches>(count, StringComparer.OrdinalIgnoreCase);
                _normalized = new Dictionary<string, Matches>(count, StringComparer.OrdinalIgnoreCase);
                if (apps == null) return;
                foreach (var app in apps)
                {
                    if (app == null || string.IsNullOrEmpty(app.Name)) continue;
                    Index(_exact, app.Name, app);
                    Index(_normalized, StripPwaSuffix(app.Name), app);
                }
            }

            private static void Index(Dictionary<string, Matches> index, string name, DiscoverableApp app)
            {
                Matches matches;
                index.TryGetValue(name, out matches);
                if (matches.First == null) matches.First = app;
                if (matches.FirstPwa == null && (app.Kind == TargetKinds.EdgePwa || app.Kind == TargetKinds.ChromePwa))
                    matches.FirstPwa = app;
                index[name] = matches;
            }

            public DiscoverableApp Find(string name, string kindLabel)
            {
                Matches matches;
                if (!_exact.TryGetValue(name, out matches) &&
                    !_normalized.TryGetValue(StripPwaSuffix(name), out matches)) return null;

                bool preferPwa = string.Equals(kindLabel, "PWA", StringComparison.OrdinalIgnoreCase) ||
                                 string.Equals(kindLabel, TargetKinds.EdgePwa, StringComparison.OrdinalIgnoreCase) ||
                                 string.Equals(kindLabel, TargetKinds.ChromePwa, StringComparison.OrdinalIgnoreCase);
                return preferPwa && matches.FirstPwa != null ? matches.FirstPwa : matches.First;
            }
        }

        private static string StripPwaSuffix(string name)
        {
            if (string.IsNullOrEmpty(name)) return string.Empty;
            string s = name.Trim();
            if (s.EndsWith(" PWA", StringComparison.OrdinalIgnoreCase) && s.Length > 4)
            {
                return s.Substring(0, s.Length - 4).Trim();
            }
            if (s.EndsWith("PWA", StringComparison.OrdinalIgnoreCase) && s.Length > 3)
            {
                return s.Substring(0, s.Length - 3).Trim();
            }
            return s;
        }

        private static bool HasSection(string[] lines, string prefix)
        {
            for (int i = 0; i < lines.Length; i++)
            {
                if (lines[i].Trim().StartsWith(prefix, StringComparison.OrdinalIgnoreCase)) return true;
            }
            return false;
        }

        private static ParsedYamlDoc ParseYamlLines(string[] lines)
        {
            var doc = new ParsedYamlDoc();
            string currentSection = null;
            YamlItem currentItem = null;

            for (int i = 0; i < lines.Length; i++)
            {
                string raw = lines[i];
                if (string.IsNullOrWhiteSpace(raw)) continue;

                int indent = 0;
                while (indent < raw.Length && raw[indent] == ' ') indent++;
                string trimmed = raw.Trim();
                if (trimmed.Length == 0 || trimmed[0] == '#') continue;

                // Top-level key
                if (indent == 0 && !trimmed.StartsWith("-"))
                {
                    currentItem = null;
                    string key, val;
                    if (!SplitYamlKeyValue(trimmed, out key, out val)) continue;

                    if (key == "show_volume_osd")
                    {
                        bool b; if (TryParseBool(val, out b)) doc.ShowVolumeOsd = b;
                        currentSection = null;
                    }
                    else if (key == "start_minimized_to_tray")
                    {
                        bool b; if (TryParseBool(val, out b)) doc.StartMinimizedToTray = b;
                        currentSection = null;
                    }
                    else if (key == "start_with_windows")
                    {
                        bool b; if (TryParseBool(val, out b)) doc.StartWithWindows = b;
                        currentSection = null;
                    }
                    else if (key == "built_in_actions" || key == "custom_hotkeys")
                    {
                        currentSection = key;
                    }
                    else
                    {
                        currentSection = null;
                    }
                    continue;
                }

                if (currentSection != "built_in_actions" && currentSection != "custom_hotkeys") continue;
                if (trimmed == "[]") continue;

                if (trimmed.StartsWith("- "))
                {
                    currentItem = new YamlItem();
                    if (currentSection == "built_in_actions") doc.BuiltInActions.Add(currentItem);
                    else doc.CustomHotkeys.Add(currentItem);

                    trimmed = trimmed.Substring(2).Trim();
                }
                if (currentItem != null)
                {
                    string k, v;
                    if (SplitYamlKeyValue(trimmed, out k, out v))
                    {
                        currentItem.Set(k, v);
                    }
                }
            }

            return doc;
        }

        private static bool SplitYamlKeyValue(string line, out string key, out string val)
        {
            key = null;
            val = null;
            int colon = line.IndexOf(':');
            if (colon <= 0) return false;

            key = line.Substring(0, colon).Trim();
            int start = colon + 1;
            while (start < line.Length && char.IsWhiteSpace(line[start])) start++;
            string rawVal = line.Substring(start);
            val = UnquoteYamlScalar(rawVal);
            return true;
        }

        private static string UnquoteYamlScalar(string raw)
        {
            if (string.IsNullOrEmpty(raw)) return string.Empty;

            if (raw.Length >= 2 && raw[0] == '"' && raw[raw.Length - 1] == '"')
            {
                var sb = new StringBuilder(raw.Length - 2);
                for (int i = 1; i < raw.Length - 1; i++)
                {
                    char c = raw[i];
                    if (c == '\\' && i + 1 < raw.Length - 1)
                    {
                        char next = raw[++i];
                        if (next == 'n') sb.Append('\n');
                        else if (next == 'r') sb.Append('\r');
                        else if (next == 't') sb.Append('\t');
                        else if (next == '\\') sb.Append('\\');
                        else if (next == '"') sb.Append('"');
                        else sb.Append(next);
                    }
                    else
                    {
                        sb.Append(c);
                    }
                }
                return sb.ToString();
            }

            if (raw.Length >= 2 && raw[0] == '\'' && raw[raw.Length - 1] == '\'')
            {
                return raw.Substring(1, raw.Length - 2).Replace("''", "'");
            }

            // Strip trailing inline comment for unquoted values
            int hashIdx = raw.IndexOf(" #", StringComparison.Ordinal);
            if (hashIdx >= 0)
            {
                raw = raw.Substring(0, hashIdx).Trim();
            }
            return raw;
        }

        private static bool IsSafeLocalFilePath(string path)
        {
            if (string.IsNullOrWhiteSpace(path)) return false;
            string p = path.Trim();
            // Reject UNC network paths and URI schemes
            if (p.StartsWith(@"\\", StringComparison.Ordinal) || p.StartsWith("//", StringComparison.Ordinal)) return false;
            if (p.IndexOf("://", StringComparison.Ordinal) >= 0) return false;
            if (p.Length < 3 || !char.IsLetter(p[0]) || p[1] != ':' || (p[2] != '\\' && p[2] != '/')) return false;
            for (int i = 0; i < p.Length; i++)
            {
                if (p[i] == '\r' || p[i] == '\n' || p[i] == '\0') return false;
            }
            return true;
        }

        private static bool TryParseBool(string text, out bool value)
        {
            value = false;
            if (string.IsNullOrEmpty(text)) return false;
            if (string.Equals(text, "true", StringComparison.OrdinalIgnoreCase)) { value = true; return true; }
            if (string.Equals(text, "false", StringComparison.OrdinalIgnoreCase)) { value = false; return true; }
            return false;
        }
    }
}
