using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Shapes;
using KeyVoke.Models;
using KeyVoke.Services;

namespace KeyVoke.UI
{
    public partial class MainWindow : Window
    {
        private class CustomRowViewModel
        {
            public CustomHotkeyEntry Entry { get; set; }
            public string Name { get { return Entry.Name; } }
            public string KindLabel { get { return TargetKinds.GetDisplayLabel(Entry.Kind); } }
            public string HotkeyDisplay { get { return Entry.Hotkey != null ? Entry.Hotkey.DisplayText : "未设置"; } }
            public bool Enabled { get { return Entry.Enabled; } }
            public ImageSource Icon { get; set; }
            public Visibility FallbackVisibility
            {
                get { return Icon == null ? Visibility.Visible : Visibility.Collapsed; }
            }
            public Thickness DividerThickness { get; set; }
            public string ErrorMessage { get; set; }
            public Visibility ErrorVisibility
            {
                get { return string.IsNullOrEmpty(ErrorMessage) ? Visibility.Collapsed : Visibility.Visible; }
            }
            public string NameInitial
            {
                get
                {
                    if (string.IsNullOrEmpty(Entry.Name)) return "?";
                    return Entry.Name.Substring(0, 1).ToUpperInvariant();
                }
            }
            public string Subtitle
            {
                get
                {
                    if (Entry.Kind == TargetKinds.File) return Entry.Target;
                    if (!string.IsNullOrEmpty(Entry.ExecutablePath)) return System.IO.Path.GetFileName(Entry.ExecutablePath);
                    return Entry.Target;
                }
            }
        }

        private class BuiltInRowViewModel
        {
            public BuiltInActionConfig Config { get; set; }
            public string Title { get { return AppConfig.GetBuiltInTitle(Config.ActionId); } }
            public string Description { get { return AppConfig.GetBuiltInDescription(Config.ActionId); } }
            public string HotkeyDisplay { get { return Config.Hotkey != null ? Config.Hotkey.DisplayText : "未设置"; } }
            public bool Enabled { get { return Config.Enabled; } }
            public string IconGlyph { get; set; }
            public string FractionNumerator { get; set; }
            public string FractionDenominator { get; set; }
            public Visibility FractionVisibility
            {
                get { return !string.IsNullOrEmpty(FractionNumerator) ? Visibility.Visible : Visibility.Collapsed; }
            }
            public Visibility GlyphVisibility
            {
                get { return string.IsNullOrEmpty(FractionNumerator) ? Visibility.Visible : Visibility.Collapsed; }
            }
            public Thickness DividerThickness { get; set; }
            public string ErrorMessage { get; set; }
            public Visibility ErrorVisibility
            {
                get { return string.IsNullOrEmpty(ErrorMessage) ? Visibility.Collapsed : Visibility.Visible; }
            }
        }

        private readonly App _app;
        private readonly Dictionary<string, ImageSource> _iconCache = new Dictionary<string, ImageSource>();

        public MainWindow(App app)
        {
            InitializeComponent();
            _app = app;

            Title = AppBranding.DisplayName;
            AppTitleText.Text = AppBranding.DisplayName;
            AppSubtitleBadge.Visibility = AppBranding.IsSimplifiedChinese ? Visibility.Visible : Visibility.Collapsed;
            ApplyLocalization();

            SourceInitialized += delegate { ThemeService.ApplyWindowChromeAttributes(this); };
            Loaded += delegate { RefreshView(); };
            ThemeService.ThemeChanged += OnThemeChanged;
        }

        private void OnThemeChanged(object sender, EventArgs e)
        {
            Dispatcher.BeginInvoke(new Action(delegate
            {
                _iconCache.Clear();
                RefreshView();
            }));
        }

        protected override void OnClosed(EventArgs e)
        {
            ThemeService.ThemeChanged -= OnThemeChanged;
            base.OnClosed(e);
        }

        protected override void OnClosing(CancelEventArgs e)
        {
            if (!_app.IsExiting)
            {
                e.Cancel = true;
                Hide();
                return;
            }
            base.OnClosing(e);
        }

        private void MainWindow_PreviewKeyDown(object sender, KeyEventArgs e)
        {
            if (e.Key == Key.Escape && Keyboard.Modifiers == ModifierKeys.None)
            {
                Hide();
                e.Handled = true;
                return;
            }

            if (e.Key == Key.N && Keyboard.Modifiers == ModifierKeys.Control)
            {
                AddCustomBtn_Click(this, new RoutedEventArgs());
                e.Handled = true;
            }
        }

        public void RefreshView()
        {
            AppConfig cfg = _app.Config;
            if (cfg == null) return;

            UpdatePauseBadge();

            // Custom hotkeys
            List<CustomHotkeyEntry> sortedCustom = GetSortedCustomEntries(cfg);
            var customRows = new List<CustomRowViewModel>();
            for (int i = 0; i < sortedCustom.Count; i++)
            {
                CustomHotkeyEntry entry = sortedCustom[i];
                string err;
                _app.Hotkeys.RegistrationErrors.TryGetValue("custom:" + entry.Id, out err);

                customRows.Add(new CustomRowViewModel
                {
                    Entry = entry,
                    Icon = GetCachedIcon(entry),
                    DividerThickness = i == 0 ? new Thickness(0) : new Thickness(0, 1, 0, 0),
                    ErrorMessage = err
                });
            }

            CustomHotkeysList.ItemsSource = customRows;
            CustomCountText.Text = AppBranding.IsSimplifiedChinese ? (customRows.Count + " 项") : (customRows.Count + (customRows.Count == 1 ? " item" : " items"));
            CustomSortBar.Visibility = customRows.Count > 1 ? Visibility.Visible : Visibility.Collapsed;
            UpdateSortButtons(cfg);
            EmptyCustomCard.Visibility = customRows.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
            CustomListCard.Visibility = customRows.Count > 0 ? Visibility.Visible : Visibility.Collapsed;

            // Built-in hotkeys
            var builtInRows = new List<BuiltInRowViewModel>();
            for (int i = 0; i < cfg.BuiltInActions.Count; i++)
            {
                BuiltInActionConfig action = cfg.BuiltInActions[i];
                string err;
                _app.Hotkeys.RegistrationErrors.TryGetValue("builtin:" + action.ActionId, out err);

                string num = null;
                string den = null;
                if (action.ActionId == BuiltInActionIds.WindowThreeQuarters)
                {
                    num = "3";
                    den = "4";
                }
                else if (action.ActionId == BuiltInActionIds.WindowTwoThirds)
                {
                    num = "2";
                    den = "3";
                }

                builtInRows.Add(new BuiltInRowViewModel
                {
                    Config = action,
                    IconGlyph = GetBuiltInGlyph(action.ActionId),
                    FractionNumerator = num,
                    FractionDenominator = den,
                    DividerThickness = i == 0 ? new Thickness(0) : new Thickness(0, 1, 0, 0),
                    ErrorMessage = err
                });
            }
            BuiltInHotkeysList.ItemsSource = builtInRows;

            // Footer toggles
            AutoStartToggle.IsChecked = AutoStartService.IsEnabled();
            StartMinimizedToggle.IsChecked = cfg.StartMinimizedToTray;
            VolumeOsdToggle.IsChecked = cfg.ShowVolumeOsd;
        }

        private void UpdatePauseBadge()
        {
            PauseToggleBtn.ApplyTemplate();
            var pill = PauseToggleBtn.Template.FindName("StatusPill", PauseToggleBtn) as Border;
            var dot = PauseToggleBtn.Template.FindName("StatusDot", PauseToggleBtn) as Ellipse;
            var label = PauseToggleBtn.Template.FindName("StatusLabel", PauseToggleBtn) as TextBlock;
            if (pill == null || dot == null || label == null) return;

            bool paused = _app.Hotkeys.IsPaused;
            if (paused)
            {
                pill.Background = (Brush)FindResource("WarningSoftBrush");
                dot.Fill = (Brush)FindResource("WarningBrush");
                label.Foreground = (Brush)FindResource("WarningBrush");
                label.Text = AppBranding.T("已暂停（点击恢复）", "Paused (click to resume)");
            }
            else
            {
                pill.Background = (Brush)FindResource("SuccessSoftBrush");
                dot.Fill = (Brush)FindResource("SuccessBrush");
                label.Foreground = (Brush)FindResource("SuccessBrush");
                label.Text = AppBranding.T("热键运行中", "Hotkeys Active");
            }
        }

        private ImageSource GetCachedIcon(CustomHotkeyEntry entry)
        {
            string key = (entry.IconPath ?? string.Empty) + "|" + entry.IconIndex + "|" + (entry.Target ?? string.Empty) + "|" + (entry.AppUserModelId ?? string.Empty);
            ImageSource cached;
            if (_iconCache.TryGetValue(key, out cached))
            {
                return cached;
            }
            ImageSource icon = AppDiscoveryService.ExtractIconSource(entry.IconPath, entry.IconIndex, entry.Target);
            if (icon == null && !string.IsNullOrEmpty(entry.AppUserModelId))
            {
                icon = AppDiscoveryService.ExtractShellItemIcon("shell:AppsFolder\\" + entry.AppUserModelId);
            }
            _iconCache[key] = icon;
            return icon;
        }

        private static string GetBuiltInGlyph(string actionId)
        {
            if (actionId == BuiltInActionIds.WindowThreeQuarters) return "\uE73F";
            if (actionId == BuiltInActionIds.WindowTwoThirds) return "\uE740";
            if (actionId == BuiltInActionIds.VolumeDown) return "\uE993";
            if (actionId == BuiltInActionIds.VolumeUp) return "\uE767";
            return "\uE713";
        }

        private void PauseToggleBtn_Click(object sender, RoutedEventArgs e)
        {
            _app.TogglePause();
            RefreshView();
        }

        private static List<CustomHotkeyEntry> GetSortedCustomEntries(AppConfig cfg)
        {
            var list = new List<CustomHotkeyEntry>();
            if (cfg == null || cfg.CustomHotkeys == null) return list;

            for (int i = 0; i < cfg.CustomHotkeys.Count; i++)
            {
                if (cfg.CustomHotkeys[i] != null)
                {
                    list.Add(cfg.CustomHotkeys[i]);
                }
            }

            string sortBy = cfg.CustomSortBy ?? CustomSortModes.Default;
            bool desc = cfg.CustomSortDescending;

            if (sortBy == CustomSortModes.Name)
            {
                list.Sort(delegate(CustomHotkeyEntry a, CustomHotkeyEntry b)
                {
                    int cmp = string.Compare(a.Name ?? string.Empty, b.Name ?? string.Empty, StringComparison.CurrentCultureIgnoreCase);
                    if (cmp == 0)
                    {
                        cmp = HotkeyBinding.CompareForSort(a.Hotkey, b.Hotkey);
                    }
                    return desc ? -cmp : cmp;
                });
            }
            else if (sortBy == CustomSortModes.Hotkey)
            {
                list.Sort(delegate(CustomHotkeyEntry a, CustomHotkeyEntry b)
                {
                    bool aValid = a.Hotkey != null && a.Hotkey.IsValid;
                    bool bValid = b.Hotkey != null && b.Hotkey.IsValid;
                    if (!aValid && !bValid)
                    {
                        return string.Compare(a.Name ?? string.Empty, b.Name ?? string.Empty, StringComparison.CurrentCultureIgnoreCase);
                    }
                    if (!aValid) return 1;
                    if (!bValid) return -1;

                    int cmp = HotkeyBinding.CompareForSort(a.Hotkey, b.Hotkey);
                    if (cmp == 0)
                    {
                        cmp = string.Compare(a.Name ?? string.Empty, b.Name ?? string.Empty, StringComparison.CurrentCultureIgnoreCase);
                        return cmp;
                    }
                    return desc ? -cmp : cmp;
                });
            }

            return list;
        }

        private void ApplyLocalization()
        {
            AppTaglineText.Text = AppBranding.T("全局快捷键 · 应用速启 · 窗口与音量控制", "Global Hotkeys · Instant App Switcher · Window & Volume Control");
            AddCustomBtn.Content = AppBranding.T("＋ 添加快捷键", "+ Add Hotkey");
            CustomSectionTitle.Text = AppBranding.T("应用与文件快捷键", "App & File Hotkeys");
            SortLabelText.Text = AppBranding.T("排序：", "Sort:");
            EmptyTitleText.Text = AppBranding.T("还没有自定义应用快捷键", "No custom app hotkeys yet");
            EmptyDescText.Text = AppBranding.T("支持开始菜单程序、Edge / Chrome PWA 以及任意本地文件，已打开时自动切换到对应窗口", "Supports Start Menu apps, Edge / Chrome PWAs, and local files — switches to existing windows automatically");
            EmptyAddBtn.Content = AppBranding.T("＋ 添加第一个快捷键", "+ Add First Hotkey");
            BuiltInSectionTitle.Text = AppBranding.T("内置窗口与音量快捷键", "Built-in Window & Volume Hotkeys");
            BuiltInHintText.Text = AppBranding.T("点击快捷键胶囊可自定义修改", "Click any hotkey pill to customize");
            AutoStartToggle.Content = AppBranding.T("开机自启动", "Auto-start");
            StartMinimizedToggle.Content = AppBranding.T("启动直接到托盘", "Start to tray");
            VolumeOsdToggle.Content = AppBranding.T("音量浮层提示", "Volume OSD");
            ImportYamlBtn.Content = AppBranding.T("导入 YAML", "Import");
            ExportYamlBtn.Content = AppBranding.T("导出 YAML", "Export");
            OpenConfigFolderBtn.Content = AppBranding.T("配置目录", "Config Dir");
        }

        private void UpdateSortButtons(AppConfig cfg)
        {
            string sortBy = cfg != null ? (cfg.CustomSortBy ?? CustomSortModes.Default) : CustomSortModes.Default;
            bool desc = cfg != null && cfg.CustomSortDescending;
            string arrow = desc ? " ↓" : " ↑";

            ApplySortPillStyle(SortByNameBtn, AppBranding.T("按名称", "Name"), sortBy == CustomSortModes.Name, arrow);
            ApplySortPillStyle(SortByHotkeyBtn, AppBranding.T("按快捷键", "Hotkey"), sortBy == CustomSortModes.Hotkey, arrow);
        }

        private void ApplySortPillStyle(Button btn, string baseLabel, bool active, string arrow)
        {
            if (btn == null) return;
            btn.Content = active ? (baseLabel + arrow) : baseLabel;
            btn.FontSize = 11.5;
            btn.FontWeight = active ? FontWeights.SemiBold : FontWeights.Normal;
            btn.Background = (Brush)FindResource(active ? "AccentSoftBrush" : "SubtleSurfaceBrush");
            btn.Foreground = (Brush)FindResource(active ? "AccentTextBrush" : "TextSecondaryBrush");
        }

        private void SortByNameBtn_Click(object sender, RoutedEventArgs e)
        {
            ToggleCustomSort(CustomSortModes.Name);
        }

        private void SortByHotkeyBtn_Click(object sender, RoutedEventArgs e)
        {
            ToggleCustomSort(CustomSortModes.Hotkey);
        }

        private void ToggleCustomSort(string mode)
        {
            AppConfig cfg = _app.Config;
            if (cfg == null) return;

            if (cfg.CustomSortBy == mode)
            {
                cfg.CustomSortDescending = !cfg.CustomSortDescending;
            }
            else
            {
                cfg.CustomSortBy = mode;
                cfg.CustomSortDescending = false;
            }

            ConfigService.Save(cfg);
            RefreshView();
        }

        private void AddCustomBtn_Click(object sender, RoutedEventArgs e)
        {
            bool wasPaused = _app.Hotkeys.IsPaused;
            _app.Hotkeys.SetPaused(true);
            try
            {
                var dlg = new EditHotkeyDialog(null, delegate(HotkeyBinding b)
                {
                    return _app.FindConflictDescription(b, null, null);
                });
                dlg.Owner = this;
                if (dlg.ShowDialog() == true)
                {
                    _app.Config.CustomHotkeys.Add(dlg.ResultEntry);
                    _app.SaveAndReloadHotkeys();
                }
            }
            finally
            {
                _app.Hotkeys.SetPaused(wasPaused);
                if (!wasPaused) _app.Hotkeys.ApplyConfig(_app.Config);
                RefreshView();
            }
        }

        private void EditCustomBtn_Click(object sender, RoutedEventArgs e)
        {
            var btn = sender as FrameworkElement;
            var entry = btn != null ? btn.Tag as CustomHotkeyEntry : null;
            if (entry == null) return;

            bool wasPaused = _app.Hotkeys.IsPaused;
            _app.Hotkeys.SetPaused(true);
            try
            {
                var dlg = new EditHotkeyDialog(entry, delegate(HotkeyBinding b)
                {
                    return _app.FindConflictDescription(b, entry.Id, null);
                });
                dlg.Owner = this;
                if (dlg.ShowDialog() == true)
                {
                    int idx = _app.Config.CustomHotkeys.IndexOf(entry);
                    if (idx >= 0)
                    {
                        _app.Config.CustomHotkeys[idx] = dlg.ResultEntry;
                        _app.SaveAndReloadHotkeys();
                    }
                }
            }
            finally
            {
                _app.Hotkeys.SetPaused(wasPaused);
                if (!wasPaused) _app.Hotkeys.ApplyConfig(_app.Config);
                RefreshView();
            }
        }

        private void DeleteCustomBtn_Click(object sender, RoutedEventArgs e)
        {
            var btn = sender as FrameworkElement;
            var entry = btn != null ? btn.Tag as CustomHotkeyEntry : null;
            if (entry == null) return;

            MessageBoxResult confirm = MessageBox.Show(
                this,
                "确定要删除快捷键「" + entry.Name + "」吗？",
                "确认删除",
                MessageBoxButton.YesNo,
                MessageBoxImage.Question,
                MessageBoxResult.No);
            if (confirm != MessageBoxResult.Yes) return;

            _app.Config.CustomHotkeys.Remove(entry);
            _app.SaveAndReloadHotkeys();
            RefreshView();
        }

        private void CustomToggle_Click(object sender, RoutedEventArgs e)
        {
            var chk = sender as CheckBox;
            var entry = chk != null ? chk.Tag as CustomHotkeyEntry : null;
            if (entry == null) return;

            entry.Enabled = chk.IsChecked == true;
            _app.SaveAndReloadHotkeys();
            RefreshView();
        }

        private void EditBuiltInBtn_Click(object sender, RoutedEventArgs e)
        {
            var btn = sender as FrameworkElement;
            var action = btn != null ? btn.Tag as BuiltInActionConfig : null;
            if (action == null) return;

            bool wasPaused = _app.Hotkeys.IsPaused;
            _app.Hotkeys.SetPaused(true);
            try
            {
                string title = AppConfig.GetBuiltInTitle(action.ActionId);
                HotkeyBinding defaultBinding = AppConfig.GetDefaultBuiltInHotkey(action.ActionId);

                var dlg = new RecordHotkeyDialog(title, action.Hotkey, defaultBinding, delegate(HotkeyBinding b)
                {
                    return _app.FindConflictDescription(b, null, action.ActionId);
                });
                dlg.Owner = this;
                if (dlg.ShowDialog() == true)
                {
                    action.Hotkey = dlg.ResultBinding;
                    _app.SaveAndReloadHotkeys();
                }
            }
            finally
            {
                _app.Hotkeys.SetPaused(wasPaused);
                if (!wasPaused) _app.Hotkeys.ApplyConfig(_app.Config);
                RefreshView();
            }
        }

        private void BuiltInToggle_Click(object sender, RoutedEventArgs e)
        {
            var chk = sender as CheckBox;
            var action = chk != null ? chk.Tag as BuiltInActionConfig : null;
            if (action == null) return;

            action.Enabled = chk.IsChecked == true;
            _app.SaveAndReloadHotkeys();
            RefreshView();
        }

        private void AutoStartToggle_Click(object sender, RoutedEventArgs e)
        {
            bool enabled = AutoStartToggle.IsChecked == true;
            _app.SetAutoStart(enabled);
        }

        private void StartMinimizedToggle_Click(object sender, RoutedEventArgs e)
        {
            _app.Config.StartMinimizedToTray = StartMinimizedToggle.IsChecked == true;
            ConfigService.Save(_app.Config);
        }

        private void VolumeOsdToggle_Click(object sender, RoutedEventArgs e)
        {
            _app.Config.ShowVolumeOsd = VolumeOsdToggle.IsChecked == true;
            ConfigService.Save(_app.Config);
        }

        private void ImportYamlBtn_Click(object sender, RoutedEventArgs e)
        {
            var dlg = new Microsoft.Win32.OpenFileDialog
            {
                Title = "从 YAML 导入配置",
                Filter = "YAML 配置文件 (*.yaml;*.yml)|*.yaml;*.yml|所有文件 (*.*)|*.*",
                CheckFileExists = true
            };

            if (dlg.ShowDialog(this) != true) return;

            string filePath = dlg.FileName;
            ImportYamlBtn.IsEnabled = false;
            ImportYamlBtn.Content = "导入中...";

            AppDiscoveryService.DiscoverAsync(delegate(List<DiscoverableApp> discoveredApps)
            {
                Dispatcher.BeginInvoke(new Action(delegate
                {
                    try
                    {
                        YamlImportSummary summary = ConfigService.ImportFromYamlFile(filePath, _app.Config, discoveredApps);
                        if (summary.StartWithWindows.HasValue)
                        {
                            _app.SetAutoStart(summary.StartWithWindows.Value);
                        }
                        _iconCache.Clear();
                        _app.SaveAndReloadHotkeys();
                        RefreshView();

                        var msg = new System.Text.StringBuilder();
                        msg.AppendLine("配置导入完成：");
                        msg.AppendLine("• 已更新内置快捷键：" + summary.BuiltInUpdated + " 项");
                        msg.AppendLine("• 已匹配并导入应用/文件：" + summary.CustomMatched + " 项");
                        if (summary.UnmatchedApps.Count > 0)
                        {
                            msg.AppendLine("• 本机未找到以下应用（已跳过）：");
                            for (int i = 0; i < summary.UnmatchedApps.Count; i++)
                            {
                                msg.AppendLine("  - " + summary.UnmatchedApps[i]);
                            }
                        }

                        MessageBox.Show(this, msg.ToString().TrimEnd(), "导入成功", MessageBoxButton.OK, MessageBoxImage.Information);
                    }
                    catch (Exception ex)
                    {
                        MessageBox.Show(this, "导入失败：" + ex.Message, "导入失败", MessageBoxButton.OK, MessageBoxImage.Error);
                    }
                    finally
                    {
                        ImportYamlBtn.IsEnabled = true;
                        ImportYamlBtn.Content = "导入 YAML";
                    }
                }));
            });
        }

        private void ExportYamlBtn_Click(object sender, RoutedEventArgs e)
        {
            var dlg = new Microsoft.Win32.SaveFileDialog
            {
                Title = "导出配置为 YAML",
                Filter = "YAML 配置文件 (*.yaml;*.yml)|*.yaml;*.yml|所有文件 (*.*)|*.*",
                FileName = "keyvoke-config.yaml",
                DefaultExt = ".yaml"
            };

            if (dlg.ShowDialog(this) == true)
            {
                try
                {
                    ConfigService.ExportToYamlFile(_app.Config, AutoStartService.IsEnabled(), dlg.FileName);
                    MessageBox.Show(this, "配置已成功导出至：\n" + dlg.FileName, "导出成功", MessageBoxButton.OK, MessageBoxImage.Information);
                }
                catch (Exception ex)
                {
                    MessageBox.Show(this, "导出失败：" + ex.Message, "导出失败", MessageBoxButton.OK, MessageBoxImage.Error);
                }
            }
        }

        private void OpenConfigFolderBtn_Click(object sender, RoutedEventArgs e)
        {
            try
            {
                string cfgPath = ConfigService.ConfigFilePath;
                if (File.Exists(cfgPath))
                {
                    Process.Start("explorer.exe", "/select,\"" + cfgPath + "\"");
                }
                else
                {
                    Process.Start("explorer.exe", AppDomain.CurrentDomain.BaseDirectory);
                }
            }
            catch
            {
            }
        }
    }
}
