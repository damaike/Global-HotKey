using System;
using System.IO;
using System.Runtime.Serialization.Json;
using System.Text;
using GlobalHotkey.Models;

namespace GlobalHotkey.Services
{
    public static class ConfigService
    {
        public static string ConfigFilePath
        {
            get
            {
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
                AppConfig fallback = AppConfig.CreateDefault();
                return fallback;
            }
        }

        public static void Save(AppConfig config)
        {
            if (config == null) return;
            try
            {
                config.EnsureBuiltInDefaults();
                var serializer = new DataContractJsonSerializer(typeof(AppConfig));
                string rawJson;
                using (var ms = new MemoryStream())
                {
                    serializer.WriteObject(ms, config);
                    rawJson = Encoding.UTF8.GetString(ms.ToArray());
                }

                string pretty = PrettyPrintJson(rawJson);
                string path = ConfigFilePath;
                string tmp = path + ".tmp";
                File.WriteAllText(tmp, pretty, new UTF8Encoding(false));
                if (File.Exists(path))
                {
                    File.Delete(path);
                }
                File.Move(tmp, path);
            }
            catch
            {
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
            sb.AppendLine("# Global Hotkey 配置文件");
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
    }
}
