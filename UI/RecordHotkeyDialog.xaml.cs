using System;
using System.Windows;
using System.Windows.Input;
using GlobalHotkey.Models;
using GlobalHotkey.Native;
using GlobalHotkey.Services;

namespace GlobalHotkey.UI
{
    public partial class RecordHotkeyDialog : Window
    {
        private readonly HotkeyBinding _defaultBinding;
        private readonly Func<HotkeyBinding, string> _conflictChecker;
        private HotkeyBinding _currentBinding;

        public HotkeyBinding ResultBinding
        {
            get { return _currentBinding; }
        }

        public RecordHotkeyDialog(string actionTitle, HotkeyBinding initialBinding, HotkeyBinding defaultBinding, Func<HotkeyBinding, string> conflictChecker)
        {
            InitializeComponent();
            ActionTitleText.Text = actionTitle;
            _defaultBinding = defaultBinding != null ? defaultBinding.Clone() : null;
            _conflictChecker = conflictChecker;
            _currentBinding = initialBinding != null ? initialBinding.Clone() : new HotkeyBinding();

            if (_defaultBinding == null)
            {
                ResetDefaultBtn.Visibility = Visibility.Collapsed;
            }

            SourceInitialized += delegate { ThemeService.ApplyWindowChromeAttributes(this); };
            Loaded += delegate
            {
                UpdateDisplay();
                RecorderBorder.Focus();
            };
        }

        private void RecorderBorder_MouseLeftButtonDown(object sender, MouseButtonEventArgs e)
        {
            RecorderBorder.Focus();
        }

        private void RecorderBorder_PreviewKeyDown(object sender, KeyEventArgs e)
        {
            Key key = (e.Key == Key.System) ? e.SystemKey : e.Key;
            uint vk = (uint)KeyInterop.VirtualKeyFromKey(key);
            if (vk == 0) return;

            uint mods = CaptureCurrentModifiers();

            // Tab -> jump to Save / Cancel button
            if (vk == 0x09 && mods == 0)
            {
                if (SaveBtn.IsEnabled) SaveBtn.Focus();
                else CancelBtn.Focus();
                e.Handled = true;
                return;
            }

            // Enter -> directly save if valid and no conflict
            if (vk == 0x0D && mods == 0)
            {
                UpdateDisplay();
                if (SaveBtn.IsEnabled)
                {
                    DialogResult = true;
                }
                e.Handled = true;
                return;
            }

            // Esc -> clear hotkey if set; otherwise close dialog
            if (vk == 0x1B && mods == 0)
            {
                if (_currentBinding != null && _currentBinding.IsValid)
                {
                    _currentBinding = new HotkeyBinding();
                    UpdateDisplay();
                }
                else
                {
                    DialogResult = false;
                }
                e.Handled = true;
                return;
            }

            // Backspace with no modifiers clears
            if (vk == 0x08 && mods == 0)
            {
                _currentBinding = new HotkeyBinding();
                UpdateDisplay();
                e.Handled = true;
                return;
            }

            if (HotkeyBinding.IsModifierVirtualKey(vk))
            {
                string preview = FormatModifierPreview(mods);
                if (!string.IsNullOrEmpty(preview))
                {
                    RecordedKeyText.Text = preview + " + ...";
                }
                e.Handled = true;
                return;
            }

            if (mods == 0)
            {
                ShowWarning("请至少按住一个修饰键（Ctrl / Alt / Shift / Win）");
                e.Handled = true;
                return;
            }

            _currentBinding = new HotkeyBinding(mods, vk);
            UpdateDisplay();
            e.Handled = true;
        }

        private void UpdateDisplay()
        {
            if (_currentBinding != null && _currentBinding.IsValid)
            {
                RecordedKeyText.Text = _currentBinding.DisplayText;
                string conflict = _conflictChecker != null ? _conflictChecker(_currentBinding) : null;
                if (!string.IsNullOrEmpty(conflict))
                {
                    ShowWarning("与现有快捷键冲突：" + conflict);
                    SaveBtn.IsEnabled = false;
                }
                else
                {
                    HideWarning();
                    SaveBtn.IsEnabled = true;
                }
            }
            else
            {
                RecordedKeyText.Text = "按下组合键...";
                HideWarning();
                SaveBtn.IsEnabled = false;
            }
        }

        private void ShowWarning(string msg)
        {
            WarningText.Text = msg;
            WarningText.Visibility = Visibility.Visible;
        }

        private void HideWarning()
        {
            WarningText.Text = string.Empty;
            WarningText.Visibility = Visibility.Collapsed;
        }

        private void ResetDefaultBtn_Click(object sender, RoutedEventArgs e)
        {
            if (_defaultBinding != null)
            {
                _currentBinding = _defaultBinding.Clone();
                UpdateDisplay();
            }
        }

        private void CancelBtn_Click(object sender, RoutedEventArgs e)
        {
            DialogResult = false;
        }

        private void SaveBtn_Click(object sender, RoutedEventArgs e)
        {
            if (_currentBinding != null && _currentBinding.IsValid)
            {
                DialogResult = true;
            }
        }

        public static uint CaptureCurrentModifiers()
        {
            uint mods = 0;
            ModifierKeys kbMods = Keyboard.Modifiers;
            if ((kbMods & ModifierKeys.Control) != 0 || (Win32.GetAsyncKeyState(0x11) & 0x8000) != 0)
                mods |= HotkeyBinding.MOD_CONTROL;
            if ((kbMods & ModifierKeys.Alt) != 0 || (Win32.GetAsyncKeyState(0x12) & 0x8000) != 0)
                mods |= HotkeyBinding.MOD_ALT;
            if ((kbMods & ModifierKeys.Shift) != 0 || (Win32.GetAsyncKeyState(0x10) & 0x8000) != 0)
                mods |= HotkeyBinding.MOD_SHIFT;
            if ((kbMods & ModifierKeys.Windows) != 0 ||
                (Win32.GetAsyncKeyState(0x5B) & 0x8000) != 0 ||
                (Win32.GetAsyncKeyState(0x5C) & 0x8000) != 0)
                mods |= HotkeyBinding.MOD_WIN;
            return mods;
        }

        public static string FormatModifierPreview(uint mods)
        {
            var parts = new System.Collections.Generic.List<string>();
            if ((mods & HotkeyBinding.MOD_CONTROL) != 0) parts.Add("Ctrl");
            if ((mods & HotkeyBinding.MOD_ALT) != 0) parts.Add("Alt");
            if ((mods & HotkeyBinding.MOD_SHIFT) != 0) parts.Add("Shift");
            if ((mods & HotkeyBinding.MOD_WIN) != 0) parts.Add("Win");
            return string.Join(" + ", parts.ToArray());
        }
    }
}
