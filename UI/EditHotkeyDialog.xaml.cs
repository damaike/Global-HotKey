using System;
using System.Collections.Generic;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using Microsoft.Win32;
using KeyVoke.Models;
using KeyVoke.Services;

namespace KeyVoke.UI
{
    public partial class EditHotkeyDialog : Window
    {
        private class AppListItemViewModel
        {
            public DiscoverableApp App { get; set; }
            public string Name { get { return App.Name; } }
            public string Subtitle { get { return App.Subtitle; } }
            public string KindLabel { get { return App.KindLabel; } }
            public ImageSource Icon { get { return App.Icon; } }
            public Visibility FallbackVisibility
            {
                get { return App.Icon == null ? Visibility.Visible : Visibility.Collapsed; }
            }
            public string NameInitial
            {
                get
                {
                    if (string.IsNullOrEmpty(App.Name)) return "?";
                    return App.Name.Substring(0, 1).ToUpperInvariant();
                }
            }
        }

        private static List<DiscoverableApp> _cachedApps;
        private static bool _cachedAppsThemeDark;

        private readonly CustomHotkeyEntry _workingEntry;
        private readonly Func<HotkeyBinding, string> _conflictChecker;
        private bool _suppressSelectionNameOverwrite;

        public CustomHotkeyEntry ResultEntry
        {
            get { return _workingEntry; }
        }

        public EditHotkeyDialog(CustomHotkeyEntry existing, Func<HotkeyBinding, string> conflictChecker)
        {
            InitializeComponent();
            _conflictChecker = conflictChecker;
            _workingEntry = existing != null ? existing.Clone() : new CustomHotkeyEntry();

            Title = existing != null
                ? AppBranding.T("编辑快捷键", "Edit Hotkey")
                : AppBranding.T("添加应用快捷键", "Add App Hotkey");

            ApplyLocalization();

            SourceInitialized += delegate { ThemeService.ApplyWindowChromeAttributes(this); };
            Loaded += OnLoaded;
        }

        private void ApplyLocalization()
        {
            AppModeRadio.Content = AppBranding.T("应用 / PWA", "App / PWA");
            FileModeRadio.Content = AppBranding.T("指定文件", "Local File");
            RefreshAppsBtn.Content = AppBranding.T("刷新列表", "Refresh");
            SearchPlaceholder.Text = AppBranding.T("搜索应用或 PWA（支持拼音首字母/多音字，如 TDX、CJ、ZJ）", "Search apps or PWAs...");
            FilterAllRadio.Content = AppBranding.T("全部", "All");
            FilterStartMenuRadio.Content = AppBranding.T("应用", "Apps");
            FilterPwaRadio.Content = "Edge / Chrome PWA";
            FilterUwpRadio.Content = AppBranding.T("系统应用", "System");
            DisplayNameLabel.Text = AppBranding.T("显示名称", "Display Name");
            HotkeyLabel.Text = AppBranding.T("快捷键（点击后按键）", "Hotkey (click & press)");
            HotkeyDisplayText.Text = AppBranding.T("点击录制快捷键", "Click to record");
            CancelBtn.Content = AppBranding.T("取消", "Cancel");
            SaveBtn.Content = AppBranding.T("保存", "Save");
        }

        private void OnLoaded(object sender, RoutedEventArgs e)
        {
            DisplayNameBox.Text = _workingEntry.Name ?? string.Empty;

            if (_workingEntry.Kind == TargetKinds.File)
            {
                FileModeRadio.IsChecked = true;
                FilePathBox.Text = _workingEntry.Target ?? string.Empty;
            }
            else
            {
                AppModeRadio.IsChecked = true;
            }

            UpdateModeVisibility();
            UpdateHotkeyDisplay();
            LoadDiscoveredApps(false);
            ValidateForm();

            if (AppModeRadio.IsChecked == true)
            {
                SearchBox.Focus();
            }
        }

        private void LoadDiscoveredApps(bool forceRefresh)
        {
            if (!forceRefresh && _cachedApps != null && _cachedAppsThemeDark == ThemeService.IsDark)
            {
                ApplyAppFilter();
                return;
            }

            _cachedAppsThemeDark = ThemeService.IsDark;

            AppListBox.ItemsSource = null;
            AppListStatusText.Text = AppBranding.T("正在扫描开始菜单与 Edge / Chrome PWA...", "Scanning Start Menu apps & Edge / Chrome PWAs...");
            AppListStatusText.Visibility = Visibility.Visible;
            RefreshAppsBtn.IsEnabled = false;

            AppDiscoveryService.DiscoverAsync(delegate(List<DiscoverableApp> apps)
            {
                Dispatcher.BeginInvoke(new Action(delegate
                {
                    _cachedApps = apps ?? new List<DiscoverableApp>();
                    RefreshAppsBtn.IsEnabled = true;
                    ApplyAppFilter();
                }));
            });
        }

        private void ApplyAppFilter()
        {
            if (_cachedApps == null) return;

            string query = SearchBox.Text ?? string.Empty;
            SearchPlaceholder.Visibility = string.IsNullOrEmpty(query) ? Visibility.Visible : Visibility.Collapsed;

            var scored = new List<KeyValuePair<int, DiscoverableApp>>();
            for (int i = 0; i < _cachedApps.Count; i++)
            {
                DiscoverableApp app = _cachedApps[i];
                if (!MatchesCategoryFilter(app)) continue;

                int score = PinyinMatcher.MatchScore(app.Name, app.SearchTokens, app.Subtitle, query);
                if (score > 0)
                {
                    scored.Add(new KeyValuePair<int, DiscoverableApp>(score, app));
                }
            }

            if (!string.IsNullOrWhiteSpace(query))
            {
                scored.Sort(delegate(KeyValuePair<int, DiscoverableApp> a, KeyValuePair<int, DiscoverableApp> b)
                {
                    int cmp = b.Key.CompareTo(a.Key);
                    if (cmp != 0) return cmp;
                    return string.Compare(a.Value.Name, b.Value.Name, StringComparison.CurrentCultureIgnoreCase);
                });
            }

            var vms = new List<AppListItemViewModel>(scored.Count);
            AppListItemViewModel preselected = null;
            for (int i = 0; i < scored.Count; i++)
            {
                var vm = new AppListItemViewModel { App = scored[i].Value };
                vms.Add(vm);
                if (preselected == null && IsCurrentTargetMatch(vm.App))
                {
                    preselected = vm;
                }
            }

            AppListBox.ItemsSource = vms;
            if (vms.Count == 0)
            {
                AppListStatusText.Text = string.IsNullOrWhiteSpace(query)
                    ? "未扫描到应用"
                    : "没有匹配的应用，试试其他拼音首字母或关键词";
                AppListStatusText.Visibility = Visibility.Visible;
            }
            else
            {
                AppListStatusText.Visibility = Visibility.Collapsed;
            }

            if (preselected != null)
            {
                _suppressSelectionNameOverwrite = true;
                AppListBox.SelectedItem = preselected;
                AppListBox.ScrollIntoView(preselected);
                _suppressSelectionNameOverwrite = false;
            }
        }

        private bool IsCurrentTargetMatch(DiscoverableApp app)
        {
            if (app == null || string.IsNullOrEmpty(_workingEntry.Target)) return false;
            if (string.Equals(app.Target, _workingEntry.Target, StringComparison.OrdinalIgnoreCase) &&
                string.Equals(app.Arguments ?? string.Empty, _workingEntry.Arguments ?? string.Empty, StringComparison.OrdinalIgnoreCase))
            {
                return true;
            }
            return !string.IsNullOrEmpty(app.AppUserModelId) &&
                   string.Equals(app.AppUserModelId, _workingEntry.AppUserModelId, StringComparison.OrdinalIgnoreCase);
        }

        private bool MatchesCategoryFilter(DiscoverableApp app)
        {
            if (FilterStartMenuRadio.IsChecked == true)
                return app.Kind == TargetKinds.StartMenu;
            if (FilterPwaRadio.IsChecked == true)
                return app.Kind == TargetKinds.EdgePwa || app.Kind == TargetKinds.ChromePwa;
            if (FilterUwpRadio.IsChecked == true)
                return app.Kind == TargetKinds.Uwp;
            return true;
        }

        private void ModeRadio_Checked(object sender, RoutedEventArgs e)
        {
            if (!IsLoaded) return;
            UpdateModeVisibility();
            ValidateForm();
        }

        private void UpdateModeVisibility()
        {
            bool isAppMode = AppModeRadio.IsChecked == true;
            AppPickerPanel.Visibility = isAppMode ? Visibility.Visible : Visibility.Collapsed;
            FilePickerPanel.Visibility = isAppMode ? Visibility.Collapsed : Visibility.Visible;
            RefreshAppsBtn.Visibility = isAppMode ? Visibility.Visible : Visibility.Collapsed;
        }

        private void SearchBox_TextChanged(object sender, TextChangedEventArgs e)
        {
            ApplyAppFilter();
        }

        private void SearchBox_PreviewKeyDown(object sender, KeyEventArgs e)
        {
            if (e.Key == Key.Escape)
            {
                if (!string.IsNullOrEmpty(SearchBox.Text))
                {
                    SearchBox.Clear();
                }
                else
                {
                    DialogResult = false;
                }
                e.Handled = true;
                return;
            }

            if (e.Key == Key.Down && AppListBox.Items.Count > 0)
            {
                if (AppListBox.SelectedIndex < 0) AppListBox.SelectedIndex = 0;
                else if (AppListBox.SelectedIndex + 1 < AppListBox.Items.Count) AppListBox.SelectedIndex++;
                AppListBox.ScrollIntoView(AppListBox.SelectedItem);
                e.Handled = true;
            }
            else if (e.Key == Key.Up && AppListBox.Items.Count > 0)
            {
                if (AppListBox.SelectedIndex > 0) AppListBox.SelectedIndex--;
                AppListBox.ScrollIntoView(AppListBox.SelectedItem);
                e.Handled = true;
            }
            else if (e.Key == Key.Enter && AppListBox.Items.Count > 0)
            {
                if (AppListBox.SelectedIndex < 0) AppListBox.SelectedIndex = 0;
                HotkeyBox.Focus();
                e.Handled = true;
            }
        }

        private void AppListBox_MouseDoubleClick(object sender, MouseButtonEventArgs e)
        {
            if (AppListBox.SelectedItem != null)
            {
                HotkeyBox.Focus();
            }
        }

        private void AppListBox_PreviewKeyDown(object sender, KeyEventArgs e)
        {
            if (e.Key == Key.Enter && AppListBox.SelectedItem != null)
            {
                HotkeyBox.Focus();
                e.Handled = true;
            }
        }

        private void FilterRadio_Checked(object sender, RoutedEventArgs e)
        {
            if (!IsLoaded) return;
            ApplyAppFilter();
        }

        private void RefreshAppsBtn_Click(object sender, RoutedEventArgs e)
        {
            LoadDiscoveredApps(true);
        }

        private void AppListBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
        {
            var vm = AppListBox.SelectedItem as AppListItemViewModel;
            if (vm == null || vm.App == null) return;

            DiscoverableApp app = vm.App;
            _workingEntry.Kind = app.Kind;
            _workingEntry.Target = app.Target;
            _workingEntry.Arguments = app.Arguments;
            _workingEntry.WorkingDirectory = app.WorkingDirectory;
            _workingEntry.AppUserModelId = app.AppUserModelId;
            _workingEntry.ExecutablePath = app.ExecutablePath;
            _workingEntry.IconPath = app.IconPath;
            _workingEntry.IconIndex = app.IconIndex;

            if (!_suppressSelectionNameOverwrite)
            {
                DisplayNameBox.Text = app.Name;
                _workingEntry.Name = app.Name;
            }

            ValidateForm();
        }

        private void BrowseFileBtn_Click(object sender, RoutedEventArgs e)
        {
            var dlg = new OpenFileDialog
            {
                Title = "选择要使用快捷键打开的文件",
                Filter = "所有文件 (*.*)|*.*",
                CheckFileExists = true
            };
            if (dlg.ShowDialog(this) == true)
            {
                FilePathBox.Text = dlg.FileName;
                if (string.IsNullOrWhiteSpace(DisplayNameBox.Text))
                {
                    DisplayNameBox.Text = Path.GetFileNameWithoutExtension(dlg.FileName);
                }
            }
        }

        private void FilePathBox_TextChanged(object sender, TextChangedEventArgs e)
        {
            if (!IsLoaded || FileModeRadio.IsChecked != true) return;
            string path = (FilePathBox.Text ?? string.Empty).Trim();
            _workingEntry.Kind = TargetKinds.File;
            _workingEntry.Target = path;
            _workingEntry.Arguments = string.Empty;
            _workingEntry.WorkingDirectory = File.Exists(path) ? Path.GetDirectoryName(path) : string.Empty;
            _workingEntry.AppUserModelId = string.Empty;
            _workingEntry.ExecutablePath = path.EndsWith(".exe", StringComparison.OrdinalIgnoreCase) ? path : string.Empty;
            _workingEntry.IconPath = path;
            _workingEntry.IconIndex = 0;

            ValidateForm();
        }

        private void DisplayNameBox_TextChanged(object sender, TextChangedEventArgs e)
        {
            _workingEntry.Name = (DisplayNameBox.Text ?? string.Empty).Trim();
            ValidateForm();
        }

        private void HotkeyBox_MouseLeftButtonDown(object sender, MouseButtonEventArgs e)
        {
            HotkeyBox.Focus();
        }

        private void HotkeyBox_GotFocus(object sender, RoutedEventArgs e)
        {
            HotkeyBox.BorderBrush = (Brush)FindResource("AccentBrush");
            HotkeyBox.BorderThickness = new Thickness(1.5);
            if (_workingEntry.Hotkey == null || !_workingEntry.Hotkey.IsValid)
            {
                HotkeyDisplayText.Text = "请按下组合键...";
            }
        }

        private void HotkeyBox_LostFocus(object sender, RoutedEventArgs e)
        {
            HotkeyBox.BorderBrush = (Brush)FindResource("BorderStrongBrush");
            HotkeyBox.BorderThickness = new Thickness(1);
            UpdateHotkeyDisplay();
        }

        private void HotkeyBox_PreviewKeyDown(object sender, KeyEventArgs e)
        {
            Key key = (e.Key == Key.System) ? e.SystemKey : e.Key;
            uint vk = (uint)KeyInterop.VirtualKeyFromKey(key);
            if (vk == 0) return;

            uint mods = RecordHotkeyDialog.CaptureCurrentModifiers();

            // Tab -> jump to Save button; Shift+Tab -> jump back to Search box (or File path box)
            if (vk == 0x09 && mods == 0)
            {
                if (SaveBtn.IsEnabled)
                {
                    SaveBtn.Focus();
                }
                else
                {
                    CancelBtn.Focus();
                }
                e.Handled = true;
                return;
            }

            if (vk == 0x09 && mods == HotkeyBinding.MOD_SHIFT)
            {
                if (AppModeRadio.IsChecked == true)
                {
                    SearchBox.Focus();
                    SearchBox.SelectAll();
                }
                else
                {
                    FilePathBox.Focus();
                    FilePathBox.SelectAll();
                }
                e.Handled = true;
                return;
            }

            // Enter -> directly save if hotkey is valid and has no conflicts
            if (vk == 0x0D && mods == 0)
            {
                ValidateForm();
                if (SaveBtn.IsEnabled)
                {
                    SaveBtn_Click(this, new RoutedEventArgs());
                }
                e.Handled = true;
                return;
            }

            // Esc -> clear hotkey if set; otherwise close dialog
            if (vk == 0x1B && mods == 0)
            {
                if (_workingEntry.Hotkey != null && _workingEntry.Hotkey.IsValid)
                {
                    _workingEntry.Hotkey = new HotkeyBinding();
                    UpdateHotkeyDisplay();
                    ValidateForm();
                }
                else
                {
                    DialogResult = false;
                }
                e.Handled = true;
                return;
            }

            if (vk == 0x08 && mods == 0)
            {
                _workingEntry.Hotkey = new HotkeyBinding();
                UpdateHotkeyDisplay();
                ValidateForm();
                e.Handled = true;
                return;
            }

            if (HotkeyBinding.IsModifierVirtualKey(vk))
            {
                string preview = RecordHotkeyDialog.FormatModifierPreview(mods);
                if (!string.IsNullOrEmpty(preview))
                {
                    HotkeyDisplayText.Text = preview + " + ...";
                    HotkeyDisplayText.Foreground = (Brush)FindResource("AccentTextBrush");
                }
                e.Handled = true;
                return;
            }

            if (mods == 0)
            {
                ValidationText.Text = "快捷键需至少包含一个修饰键（Ctrl / Alt / Shift / Win）";
                ValidationText.Visibility = Visibility.Visible;
                e.Handled = true;
                return;
            }

            _workingEntry.Hotkey = new HotkeyBinding(mods, vk);
            UpdateHotkeyDisplay();
            ValidateForm();
            e.Handled = true;
        }

        private void UpdateHotkeyDisplay()
        {
            if (_workingEntry.Hotkey != null && _workingEntry.Hotkey.IsValid)
            {
                HotkeyDisplayText.Text = _workingEntry.Hotkey.DisplayText;
                HotkeyDisplayText.Foreground = (Brush)FindResource("TextPrimaryBrush");
            }
            else
            {
                HotkeyDisplayText.Text = AppBranding.T("点击录制快捷键", "Click to record");
                HotkeyDisplayText.Foreground = (Brush)FindResource("TextSecondaryBrush");
            }
        }

        private void ValidateForm()
        {
            string warning = null;
            bool valid = true;

            if (FileModeRadio.IsChecked == true)
            {
                string path = (FilePathBox.Text ?? string.Empty).Trim();
                if (string.IsNullOrEmpty(path))
                {
                    valid = false;
                }
            }
            else
            {
                if (string.IsNullOrEmpty(_workingEntry.Target))
                {
                    valid = false;
                }
            }

            if (string.IsNullOrWhiteSpace(_workingEntry.Name))
            {
                valid = false;
            }

            if (_workingEntry.Hotkey == null || !_workingEntry.Hotkey.IsValid)
            {
                valid = false;
            }
            else if (_conflictChecker != null)
            {
                string conflict = _conflictChecker(_workingEntry.Hotkey);
                if (!string.IsNullOrEmpty(conflict))
                {
                    warning = "与现有快捷键冲突：" + conflict;
                    valid = false;
                }
            }

            if (!string.IsNullOrEmpty(warning))
            {
                ValidationText.Text = warning;
                ValidationText.Visibility = Visibility.Visible;
            }
            else
            {
                ValidationText.Text = string.Empty;
                ValidationText.Visibility = Visibility.Collapsed;
            }

            SaveBtn.IsEnabled = valid;
        }

        private void CancelBtn_Click(object sender, RoutedEventArgs e)
        {
            DialogResult = false;
        }

        private void SaveBtn_Click(object sender, RoutedEventArgs e)
        {
            if (FileModeRadio.IsChecked == true)
            {
                FilePathBox_TextChanged(null, null);
            }
            _workingEntry.Name = (DisplayNameBox.Text ?? string.Empty).Trim();
            DialogResult = true;
        }
    }
}
