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
            public AppIcon Icon { get; set; }
            public int Index { get; set; }
            public int Score { get; set; }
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
        private static int _scanVersion;
        private IconLoader _icons;
        private bool _closed;
        private bool _scanning;
        private List<AppListItemViewModel> _rows;
        private string _category;
        private readonly Dictionary<string, List<AppListItemViewModel>> _recent =
            new Dictionary<string, List<AppListItemViewModel>>(StringComparer.OrdinalIgnoreCase);
        private readonly Queue<string> _recentKeys = new Queue<string>();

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
            ThemeService.ThemeChanged += OnThemeChanged;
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
            ValidateForm();

            if (AppModeRadio.IsChecked == true)
            {
                LoadDiscoveredApps(false);
                SearchBox.Focus();
            }
        }

        protected override void OnClosed(EventArgs e)
        {
            _closed = true;
            if (_icons != null) _icons.Close();
            ThemeService.ThemeChanged -= OnThemeChanged;
            base.OnClosed(e);
        }

        private void OnThemeChanged(object sender, EventArgs e)
        {
            if (_rows != null) SetApps(_cachedApps);
        }

        private void LoadDiscoveredApps(bool forceRefresh)
        {
            if (_scanning || (!forceRefresh && _rows != null)) return;
            if (!forceRefresh && _cachedApps != null)
            {
                SetApps(_cachedApps);
                return;
            }

            _scanning = true;
            int version = ++_scanVersion;
            if (_icons != null) _icons.Close();
            _cachedApps = null;
            _recent.Clear();
            _rows = null;
            AppListBox.ItemsSource = null;
            AppListStatusText.Text = AppBranding.T("正在扫描开始菜单与 Edge / Chrome PWA...", "Scanning Start Menu apps & Edge / Chrome PWAs...");
            AppListStatusText.Visibility = Visibility.Visible;
            RefreshAppsBtn.IsEnabled = false;

            AppDiscoveryService.DiscoverAsync(delegate(List<DiscoverableApp> apps)
            {
                Dispatcher.BeginInvoke(new Action(delegate
                {
                    if (version != _scanVersion) return;
                    _cachedApps = apps ?? new List<DiscoverableApp>();
                    if (_closed) return;
                    _scanning = false;
                    RefreshAppsBtn.IsEnabled = true;
                    SetApps(_cachedApps);
                }));
            });
        }

        private void SetApps(List<DiscoverableApp> apps)
        {
            if (_icons != null) _icons.Close();
            _icons = new IconLoader();
            _category = null;
            _rows = new List<AppListItemViewModel>(apps.Count);
            foreach (var app in apps)
            {
                _rows.Add(new AppListItemViewModel
                {
                    App = app,
                    Index = _rows.Count,
                    Icon = new AppIcon(_icons, app.IconPath, app.IconIndex, app.Target, app.AppUserModelId)
                });
            }
            ApplyAppFilter();
        }

        private List<AppListItemViewModel> Search(string category, string query)
        {
            if (_category != category)
            {
                _recent.Clear();
                _recentKeys.Clear();
                _category = category;
            }

            if (category == "" && query.Length == 0) return _rows;
            List<AppListItemViewModel> results;
            if (_recent.TryGetValue(query, out results)) return results;

            // Every match for an extended query also matches its prefix, including
            // whitespace-stripped initials, subsequences and executable filenames.
            var candidates = _rows;
            int longest = 0;
            foreach (var pair in _recent)
            {
                if (pair.Key.Length > longest && query.StartsWith(pair.Key, StringComparison.OrdinalIgnoreCase))
                {
                    candidates = pair.Value;
                    longest = pair.Key.Length;
                }
            }

            var search = new PinyinMatcher.SearchQuery(query);
            results = new List<AppListItemViewModel>();
            foreach (var row in candidates)
            {
                var app = row.App;
                if (category != "" && app.Kind != category &&
                    !(category == TargetKinds.EdgePwa && app.Kind == TargetKinds.ChromePwa)) continue;
                row.Score = PinyinMatcher.MatchScore(app.Name, app.SearchTokens, row.Subtitle, search);
                if (row.Score > 0) results.Add(row);
            }
            if (query.Length != 0)
            {
                // Discovery already sorted by localized name. Only the new list is
                // sorted, so updating scores never changes the cached result order.
                results.Sort(delegate(AppListItemViewModel a, AppListItemViewModel b)
                {
                    int cmp = b.Score.CompareTo(a.Score);
                    return cmp != 0 ? cmp : a.Index.CompareTo(b.Index);
                });
            }

            if (_recentKeys.Count >= 8) _recent.Remove(_recentKeys.Dequeue());
            _recentKeys.Enqueue(query);
            _recent.Add(query, results);
            return results;
        }

        private void ApplyAppFilter()
        {
            if (_rows == null) return;

            string query = SearchBox.Text ?? string.Empty;
            SearchPlaceholder.Visibility = query.Length == 0 ? Visibility.Visible : Visibility.Collapsed;
            string category = FilterStartMenuRadio.IsChecked == true ? TargetKinds.StartMenu :
                FilterPwaRadio.IsChecked == true ? TargetKinds.EdgePwa :
                FilterUwpRadio.IsChecked == true ? TargetKinds.Uwp : "";
            var vms = Search(category, query.Trim());
            AppListBox.ItemsSource = vms;
            if (vms.Count == 0)
            {
                AppListStatusText.Text = string.IsNullOrWhiteSpace(query)
                    ? "未扫描到应用"
                    : "没有匹配的应用，试试其他拼音首字母或关键词";
                AppListStatusText.Visibility = Visibility.Visible;
                return;
            }

            AppListStatusText.Visibility = Visibility.Collapsed;
            if (string.IsNullOrEmpty(_workingEntry.Target)) return;
            foreach (var vm in vms)
            {
                if (!IsCurrentTargetMatch(vm.App)) continue;
                _suppressSelectionNameOverwrite = true;
                AppListBox.SelectedItem = vm;
                AppListBox.ScrollIntoView(vm);
                _suppressSelectionNameOverwrite = false;
                break;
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

        private void ModeRadio_Checked(object sender, RoutedEventArgs e)
        {
            if (!IsLoaded) return;
            UpdateModeVisibility();
            if (AppModeRadio.IsChecked == true) LoadDiscoveredApps(false);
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
