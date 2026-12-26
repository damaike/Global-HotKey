using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
using GlobalHotkey.Models;
using GlobalHotkey.Native;

namespace GlobalHotkey.Services
{
    public class HotkeyTriggeredEventArgs : EventArgs
    {
        public string Tag { get; private set; }
        public HotkeyTriggeredEventArgs(string tag)
        {
            Tag = tag;
        }
    }

    public class HotkeyManager : IDisposable
    {
        private class HookBinding
        {
            public string Tag;
            public uint Modifiers;
            public uint VirtualKey;
            public bool AllowRepeat;
            public bool IsPressed;
        }

        private HwndSource _hwndSource;
        private readonly Dictionary<int, string> _idToTag = new Dictionary<int, string>();
        private readonly Dictionary<string, string> _registrationErrors = new Dictionary<string, string>();
        private readonly List<HookBinding> _hookBindings = new List<HookBinding>();

        private IntPtr _keyboardHook = IntPtr.Zero;
        private Win32.LowLevelKeyboardProc _hookCallback;

        private int _nextId = 1000;
        private bool _isPaused;
        private AppConfig _lastConfig;

        public event EventHandler<HotkeyTriggeredEventArgs> HotkeyTriggered;

        public bool IsPaused
        {
            get { return _isPaused; }
        }

        public IDictionary<string, string> RegistrationErrors
        {
            get { return _registrationErrors; }
        }

        public HotkeyManager()
        {
            _hookCallback = LowLevelKeyboardCallback;

            var parameters = new HwndSourceParameters("GlobalHotkey_MessageSink")
            {
                Width = 0,
                Height = 0,
                PositionX = -32000,
                PositionY = -32000,
                WindowStyle = 0
            };
            _hwndSource = new HwndSource(parameters);
            _hwndSource.AddHook(WndProc);
        }

        public void SetPaused(bool paused)
        {
            if (_isPaused == paused) return;
            _isPaused = paused;
            if (_isPaused)
            {
                UnregisterAll();
            }
            else if (_lastConfig != null)
            {
                ApplyConfig(_lastConfig);
            }
        }

        public void ApplyConfig(AppConfig config)
        {
            _lastConfig = config;
            UnregisterAll();
            _registrationErrors.Clear();

            if (_isPaused || config == null || _hwndSource == null) return;

            if (config.BuiltInActions != null)
            {
                for (int i = 0; i < config.BuiltInActions.Count; i++)
                {
                    BuiltInActionConfig action = config.BuiltInActions[i];
                    if (action == null || !action.Enabled || action.Hotkey == null || !action.Hotkey.IsValid)
                        continue;

                    string tag = "builtin:" + action.ActionId;
                    bool allowRepeat = (action.ActionId == BuiltInActionIds.VolumeDown || action.ActionId == BuiltInActionIds.VolumeUp);
                    RegisterSingle(tag, action.Hotkey, allowRepeat);
                }
            }

            if (config.CustomHotkeys != null)
            {
                for (int i = 0; i < config.CustomHotkeys.Count; i++)
                {
                    CustomHotkeyEntry entry = config.CustomHotkeys[i];
                    if (entry == null || !entry.Enabled || entry.Hotkey == null || !entry.Hotkey.IsValid)
                        continue;

                    string tag = "custom:" + entry.Id;
                    RegisterSingle(tag, entry.Hotkey, false);
                }
            }

            if (_hookBindings.Count > 0)
            {
                EnsureHookInstalled();
            }
            else
            {
                UninstallHook();
            }
        }

        private void RegisterSingle(string tag, HotkeyBinding binding, bool allowRepeat)
        {
            int id = _nextId++;
            uint mods = binding.Modifiers;
            if (!allowRepeat)
            {
                mods |= Win32.MOD_NOREPEAT;
            }

            bool ok = Win32.RegisterHotKey(_hwndSource.Handle, id, mods, binding.VirtualKey);
            if (ok)
            {
                _idToTag[id] = tag;
            }
            else
            {
                // Fallback to lightweight low-level keyboard hook when RegisterHotKey is blocked/occupied (e.g. Win+F11)
                _hookBindings.Add(new HookBinding
                {
                    Tag = tag,
                    Modifiers = binding.Modifiers,
                    VirtualKey = binding.VirtualKey,
                    AllowRepeat = allowRepeat,
                    IsPressed = false
                });
            }
        }

        private void EnsureHookInstalled()
        {
            if (_keyboardHook != IntPtr.Zero) return;
            try
            {
                using (Process curProcess = Process.GetCurrentProcess())
                using (ProcessModule curModule = curProcess.MainModule)
                {
                    IntPtr hMod = Win32.GetModuleHandle(curModule != null ? curModule.ModuleName : null);
                    _keyboardHook = Win32.SetWindowsHookEx(Win32.WH_KEYBOARD_LL, _hookCallback, hMod, 0);
                }
            }
            catch
            {
                _keyboardHook = IntPtr.Zero;
            }

            if (_keyboardHook == IntPtr.Zero)
            {
                for (int i = 0; i < _hookBindings.Count; i++)
                {
                    _registrationErrors[_hookBindings[i].Tag] = "快捷键已被系统或其他应用占用";
                }
            }
        }

        private void UninstallHook()
        {
            if (_keyboardHook != IntPtr.Zero)
            {
                Win32.UnhookWindowsHookEx(_keyboardHook);
                _keyboardHook = IntPtr.Zero;
            }
        }

        private IntPtr LowLevelKeyboardCallback(int nCode, IntPtr wParam, IntPtr lParam)
        {
            if (nCode >= 0 && !_isPaused && _hookBindings.Count > 0)
            {
                int msg = wParam.ToInt32();
                Win32.KBDLLHOOKSTRUCT info = (Win32.KBDLLHOOKSTRUCT)Marshal.PtrToStructure(lParam, typeof(Win32.KBDLLHOOKSTRUCT));

                if ((info.flags & Win32.LLKHF_INJECTED) == 0)
                {
                    if (msg == Win32.WM_KEYUP || msg == Win32.WM_SYSKEYUP)
                    {
                        for (int i = 0; i < _hookBindings.Count; i++)
                        {
                            if (_hookBindings[i].VirtualKey == info.vkCode)
                            {
                                _hookBindings[i].IsPressed = false;
                            }
                        }
                    }
                    else if (msg == Win32.WM_KEYDOWN || msg == Win32.WM_SYSKEYDOWN)
                    {
                        uint currentMods = GetLiveModifiers();
                        for (int i = 0; i < _hookBindings.Count; i++)
                        {
                            HookBinding hb = _hookBindings[i];
                            if (hb.VirtualKey == info.vkCode && hb.Modifiers == currentMods)
                            {
                                bool shouldFire = hb.AllowRepeat || !hb.IsPressed;
                                hb.IsPressed = true;

                                // Prevent Start Menu pop-up when releasing Win key after swallowing a Win+Key combo
                                if ((hb.Modifiers & HotkeyBinding.MOD_WIN) != 0)
                                {
                                    Win32.keybd_event(0xE8, 0, Win32.KEYEVENTF_KEYUP, UIntPtr.Zero);
                                }

                                if (shouldFire)
                                {
                                    string capturedTag = hb.Tag;
                                    if (Application.Current != null)
                                    {
                                        Application.Current.Dispatcher.BeginInvoke(new Action(delegate
                                        {
                                            RaiseHotkeyTriggered(capturedTag);
                                        }));
                                    }
                                }

                                return (IntPtr)1;
                            }
                        }
                    }
                }
            }

            return Win32.CallNextHookEx(_keyboardHook, nCode, wParam, lParam);
        }

        private static uint GetLiveModifiers()
        {
            uint mods = 0;
            if ((Win32.GetAsyncKeyState(0x11) & 0x8000) != 0) mods |= HotkeyBinding.MOD_CONTROL;
            if ((Win32.GetAsyncKeyState(0x12) & 0x8000) != 0) mods |= HotkeyBinding.MOD_ALT;
            if ((Win32.GetAsyncKeyState(0x10) & 0x8000) != 0) mods |= HotkeyBinding.MOD_SHIFT;
            if ((Win32.GetAsyncKeyState(0x5B) & 0x8000) != 0 || (Win32.GetAsyncKeyState(0x5C) & 0x8000) != 0)
                mods |= HotkeyBinding.MOD_WIN;
            return mods;
        }

        public void UnregisterAll()
        {
            UninstallHook();
            _hookBindings.Clear();

            if (_hwndSource != null)
            {
                foreach (int id in _idToTag.Keys)
                {
                    Win32.UnregisterHotKey(_hwndSource.Handle, id);
                }
            }
            _idToTag.Clear();
            _nextId = 1000;
        }

        private IntPtr WndProc(IntPtr hwnd, int msg, IntPtr wParam, IntPtr lParam, ref bool handled)
        {
            if (msg == Win32.WM_HOTKEY)
            {
                int id = wParam.ToInt32();
                string tag;
                if (_idToTag.TryGetValue(id, out tag))
                {
                    handled = true;
                    RaiseHotkeyTriggered(tag);
                }
            }
            return IntPtr.Zero;
        }

        private void RaiseHotkeyTriggered(string tag)
        {
            EventHandler<HotkeyTriggeredEventArgs> handler = HotkeyTriggered;
            if (handler != null)
            {
                handler(this, new HotkeyTriggeredEventArgs(tag));
            }
        }

        public void Dispose()
        {
            UnregisterAll();
            if (_hwndSource != null)
            {
                _hwndSource.RemoveHook(WndProc);
                _hwndSource.Dispose();
                _hwndSource = null;
            }
        }
    }
}
