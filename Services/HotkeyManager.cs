using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Windows;
using Forms = System.Windows.Forms;
using KeyVoke.Models;
using KeyVoke.Native;

namespace KeyVoke.Services
{
    public class HotkeyTriggeredEventArgs : EventArgs
    {
        public string Tag { get; private set; }
        public string ActionId { get; private set; }
        public CustomHotkeyEntry Entry { get; private set; }

        internal HotkeyTriggeredEventArgs(string actionId, CustomHotkeyEntry entry)
        {
            ActionId = actionId;
            Entry = entry;
            Tag = entry == null ? "builtin:" + actionId : "custom:" + entry.Id;
        }
    }

    public class HotkeyManager : IDisposable
    {
        private class HookBinding
        {
            public HotkeyTriggeredEventArgs Action;
            public uint Modifiers;
            public bool AllowRepeat;
            public bool IsPressed;
        }

        // A message-only HWND receives WM_HOTKEY without initializing a WPF render target.
        private sealed class HotkeyWindow : Forms.NativeWindow
        {
            private readonly HotkeyManager _manager;

            public HotkeyWindow(HotkeyManager manager)
            {
                _manager = manager;
                CreateHandle(new Forms.CreateParams { Caption = "KeyVoke_MessageSink", Parent = new IntPtr(-3) });
            }

            protected override void WndProc(ref Forms.Message message)
            {
                HotkeyTriggeredEventArgs action;
                if (message.Msg == Win32.WM_HOTKEY && _manager._registered.TryGetValue(message.WParam.ToInt32(), out action))
                {
                    _manager.RaiseHotkeyTriggered(action);
                    return;
                }
                base.WndProc(ref message);
            }
        }

        private HotkeyWindow _window;
        private readonly Dictionary<int, HotkeyTriggeredEventArgs> _registered = new Dictionary<int, HotkeyTriggeredEventArgs>();
        private readonly Dictionary<string, string> _registrationErrors = new Dictionary<string, string>();
        private readonly Dictionary<uint, List<HookBinding>> _hookBindings = new Dictionary<uint, List<HookBinding>>();

        private IntPtr _keyboardHook = IntPtr.Zero;
        private readonly Win32.LowLevelKeyboardProc _hookCallback;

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
            _window = new HotkeyWindow(this);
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

            if (_isPaused || config == null || _window == null) return;

            if (config.BuiltInActions != null)
            {
                for (int i = 0; i < config.BuiltInActions.Count; i++)
                {
                    BuiltInActionConfig action = config.BuiltInActions[i];
                    if (action == null || !action.Enabled || action.Hotkey == null || !action.Hotkey.IsValid)
                        continue;

                    bool allowRepeat = (action.ActionId == BuiltInActionIds.VolumeDown || action.ActionId == BuiltInActionIds.VolumeUp);
                    RegisterSingle(new HotkeyTriggeredEventArgs(action.ActionId, null), action.Hotkey, allowRepeat);
                }
            }

            if (config.CustomHotkeys != null)
            {
                for (int i = 0; i < config.CustomHotkeys.Count; i++)
                {
                    CustomHotkeyEntry entry = config.CustomHotkeys[i];
                    if (entry == null || !entry.Enabled || entry.Hotkey == null || !entry.Hotkey.IsValid)
                        continue;

                    RegisterSingle(new HotkeyTriggeredEventArgs(null, entry), entry.Hotkey, false);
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

        private void RegisterSingle(HotkeyTriggeredEventArgs action, HotkeyBinding binding, bool allowRepeat)
        {
            int id = _nextId++;
            uint mods = binding.Modifiers;
            if (!allowRepeat)
            {
                mods |= Win32.MOD_NOREPEAT;
            }

            bool ok = Win32.RegisterHotKey(_window.Handle, id, mods, binding.VirtualKey);
            if (ok)
            {
                _registered[id] = action;
            }
            else
            {
                // Fallback to lightweight low-level keyboard hook when RegisterHotKey is blocked/occupied (e.g. Win+F11)
                List<HookBinding> bindings;
                if (!_hookBindings.TryGetValue(binding.VirtualKey, out bindings))
                {
                    bindings = new List<HookBinding>();
                    _hookBindings.Add(binding.VirtualKey, bindings);
                }
                bindings.Add(new HookBinding
                {
                    Action = action,
                    Modifiers = binding.Modifiers,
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
                _keyboardHook = Win32.SetWindowsHookEx(Win32.WH_KEYBOARD_LL, _hookCallback, Win32.GetModuleHandle(null), 0);
            }
            catch
            {
                _keyboardHook = IntPtr.Zero;
            }

            if (_keyboardHook == IntPtr.Zero)
            {
                foreach (var bindings in _hookBindings.Values)
                {
                    foreach (var binding in bindings)
                        _registrationErrors[binding.Action.Tag] = "快捷键已被系统或其他应用占用";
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
                // KBDLLHOOKSTRUCT starts with three DWORDs: vkCode, scanCode, flags.
                // Unrelated keys need neither a boxed struct nor any modifier queries.
                List<HookBinding> bindings;
                if (_hookBindings.TryGetValue((uint)Marshal.ReadInt32(lParam), out bindings) &&
                    ((uint)Marshal.ReadInt32(lParam, 8) & Win32.LLKHF_INJECTED) == 0)
                {
                    if (msg == Win32.WM_KEYUP || msg == Win32.WM_SYSKEYUP)
                    {
                        for (int i = 0; i < bindings.Count; i++)
                            bindings[i].IsPressed = false;
                    }
                    else if (msg == Win32.WM_KEYDOWN || msg == Win32.WM_SYSKEYDOWN)
                    {
                        uint currentMods = GetLiveModifiers();
                        for (int i = 0; i < bindings.Count; i++)
                        {
                            HookBinding hb = bindings[i];
                            if (hb.Modifiers == currentMods)
                            {
                                bool shouldFire = hb.AllowRepeat || !hb.IsPressed;
                                hb.IsPressed = true;

                                // Prevent Start Menu pop-up when releasing Win key after swallowing a Win+Key combo
                                if ((hb.Modifiers & HotkeyBinding.MOD_WIN) != 0)
                                {
                                    Win32.keybd_event(0xE8, 0, Win32.KEYEVENTF_KEYUP, UIntPtr.Zero);
                                }

                                if (shouldFire) QueueHookAction(bindings, hb);

                                return (IntPtr)1;
                            }
                        }
                    }
                }
            }

            return Win32.CallNextHookEx(_keyboardHook, nCode, wParam, lParam);
        }

        private void QueueHookAction(List<HookBinding> bindings, HookBinding binding)
        {
            var app = Application.Current;
            if (app == null) return;
            app.Dispatcher.BeginInvoke(new Action(delegate
            {
                // The registration may have been removed while the callback was queued.
                if (!_isPaused && bindings.Contains(binding)) RaiseHotkeyTriggered(binding.Action);
            }));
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
            foreach (var bindings in _hookBindings.Values) bindings.Clear();
            _hookBindings.Clear();

            if (_window != null)
            {
                foreach (int id in _registered.Keys)
                {
                    Win32.UnregisterHotKey(_window.Handle, id);
                }
            }
            _registered.Clear();
            _nextId = 1000;
        }

        private void RaiseHotkeyTriggered(HotkeyTriggeredEventArgs action)
        {
            EventHandler<HotkeyTriggeredEventArgs> handler = HotkeyTriggered;
            if (handler != null)
            {
                handler(this, action);
            }
        }

        public void Dispose()
        {
            UnregisterAll();
            if (_window != null)
            {
                _window.DestroyHandle();
                _window = null;
            }
        }
    }
}
