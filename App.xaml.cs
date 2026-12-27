using System;
using System.Threading;
using System.Windows;
using KeyVoke.Models;
using KeyVoke.Native;
using KeyVoke.Services;
using KeyVoke.UI;

namespace KeyVoke
{
    public partial class App : Application
    {
        private const string MutexName = "Local\\KeyVoke_SingleInstance_7E2B8D3C";
        private const string WakeupEventName = "Local\\KeyVoke_Wakeup_7E2B8D3C";

        private Mutex _instanceMutex;
        private EventWaitHandle _wakeupEvent;
        private Thread _wakeupThread;

        private AppConfig _config;
        private HotkeyManager _hotkeyManager;
        private TrayService _trayService;
        private MainWindow _mainWindow;
        private VolumeOsdWindow _volumeOsd;
        private bool _isExiting;

        public AppConfig Config { get { return _config; } }
        public HotkeyManager Hotkeys { get { return _hotkeyManager; } }
        public bool IsExiting { get { return _isExiting; } }

        protected override void OnStartup(StartupEventArgs e)
        {
            base.OnStartup(e);

            DispatcherUnhandledException += OnDispatcherUnhandledException;
            AppDomain.CurrentDomain.UnhandledException += OnDomainUnhandledException;
            AppDomain.CurrentDomain.ProcessExit += OnProcessExit;

            bool createdNew;
            _instanceMutex = new Mutex(true, MutexName, out createdNew);
            if (!createdNew)
            {
                // Signal existing tray instance to show its settings window
                try
                {
                    EventWaitHandle existingEvent = EventWaitHandle.OpenExisting(WakeupEventName);
                    existingEvent.Set();
                    existingEvent.Close();
                }
                catch
                {
                }
                Shutdown();
                return;
            }

            StartWakeupListener();

            if (e.Args != null)
            {
                for (int i = 0; i < e.Args.Length; i++)
                {
                    if (e.Args[i] != null && e.Args[i].StartsWith("--lang=", StringComparison.OrdinalIgnoreCase))
                    {
                        AppBranding.SetLanguageOverride(e.Args[i].Substring(7));
                    }
                }
            }

            ThemeService.Initialize();
            AutoStartService.SyncIfMoved();
            _config = ConfigService.Load();

            _hotkeyManager = new HotkeyManager();
            _hotkeyManager.HotkeyTriggered += OnHotkeyTriggered;
            _hotkeyManager.ApplyConfig(_config);

            _trayService = new TrayService();
            _trayService.OpenRequested += delegate { ShowMainWindow(); };
            _trayService.ToggleWindowRequested += delegate { ToggleMainWindow(); };
            _trayService.TogglePauseRequested += delegate { TogglePause(); };
            _trayService.ToggleAutoStartRequested += delegate { SetAutoStart(!AutoStartService.IsEnabled()); };
            _trayService.ExitRequested += delegate { ExitApplication(); };
            _trayService.UpdateState(_hotkeyManager.IsPaused, AutoStartService.IsEnabled());

            // Open main window by default unless user configured "start minimized to tray" (or passed --tray)
            bool forceShow = false;
            bool forceTray = false;
            if (e.Args != null)
            {
                for (int i = 0; i < e.Args.Length; i++)
                {
                    if (string.Equals(e.Args[i], "--show", StringComparison.OrdinalIgnoreCase)) forceShow = true;
                    if (string.Equals(e.Args[i], "--tray", StringComparison.OrdinalIgnoreCase)) forceTray = true;
                }
            }

            if (forceShow || (!forceTray && !_config.StartMinimizedToTray))
            {
                ShowMainWindow();
            }
        }

        private void StartWakeupListener()
        {
            try
            {
                _wakeupEvent = new EventWaitHandle(false, EventResetMode.AutoReset, WakeupEventName);
                _wakeupThread = new Thread(delegate()
                {
                    while (!_isExiting)
                    {
                        try
                        {
                            if (_wakeupEvent.WaitOne())
                            {
                                if (_isExiting) break;
                                Dispatcher.BeginInvoke(new Action(ShowMainWindow));
                            }
                        }
                        catch
                        {
                            break;
                        }
                    }
                });
                _wakeupThread.IsBackground = true;
                _wakeupThread.Start();
            }
            catch
            {
            }
        }

        public void ToggleMainWindow()
        {
            if (_mainWindow != null && _mainWindow.IsVisible && _mainWindow.WindowState != WindowState.Minimized)
            {
                _mainWindow.Hide();
            }
            else
            {
                ShowMainWindow();
            }
        }

        public void ShowMainWindow()
        {
            if (_mainWindow == null)
            {
                _mainWindow = new MainWindow(this);
            }

            _mainWindow.RefreshView();
            if (!_mainWindow.IsVisible)
            {
                _mainWindow.Show();
            }
            if (_mainWindow.WindowState == WindowState.Minimized)
            {
                _mainWindow.WindowState = WindowState.Normal;
            }
            _mainWindow.Activate();
        }

        public void TogglePause()
        {
            _hotkeyManager.SetPaused(!_hotkeyManager.IsPaused);
            _trayService.UpdateState(_hotkeyManager.IsPaused, AutoStartService.IsEnabled());
            if (_mainWindow != null && _mainWindow.IsVisible)
            {
                _mainWindow.RefreshView();
            }
        }

        public void SetAutoStart(bool enabled)
        {
            AutoStartService.SetEnabled(enabled);
            _trayService.UpdateState(_hotkeyManager.IsPaused, AutoStartService.IsEnabled());
            if (_mainWindow != null && _mainWindow.IsVisible)
            {
                _mainWindow.RefreshView();
            }
        }

        public void SaveAndReloadHotkeys()
        {
            string err;
            if (!ConfigService.Save(_config, out err) && _mainWindow != null && _mainWindow.IsVisible)
            {
                MessageBox.Show(_mainWindow, "保存配置失败，请检查程序所在目录是否有写入权限：\n" + err, "保存失败", MessageBoxButton.OK, MessageBoxImage.Warning);
            }
            _hotkeyManager.ApplyConfig(_config);
        }

        public string FindConflictDescription(HotkeyBinding candidate, string excludeCustomId, string excludeBuiltInId)
        {
            if (candidate == null || !candidate.IsValid || _config == null) return null;

            for (int i = 0; i < _config.BuiltInActions.Count; i++)
            {
                BuiltInActionConfig act = _config.BuiltInActions[i];
                if (act.ActionId == excludeBuiltInId) continue;
                if (act.Hotkey != null && act.Hotkey.EqualsBinding(candidate))
                {
                    return AppConfig.GetBuiltInTitle(act.ActionId);
                }
            }

            for (int i = 0; i < _config.CustomHotkeys.Count; i++)
            {
                CustomHotkeyEntry entry = _config.CustomHotkeys[i];
                if (entry.Id == excludeCustomId) continue;
                if (entry.Hotkey != null && entry.Hotkey.EqualsBinding(candidate))
                {
                    return entry.Name;
                }
            }

            return null;
        }

        private void OnHotkeyTriggered(object sender, HotkeyTriggeredEventArgs e)
        {
            if (string.IsNullOrEmpty(e.Tag)) return;

            if (e.Tag.StartsWith("builtin:", StringComparison.Ordinal))
            {
                string actionId = e.Tag.Substring(8);
                ExecuteBuiltInAction(actionId);
            }
            else if (e.Tag.StartsWith("custom:", StringComparison.Ordinal))
            {
                string id = e.Tag.Substring(7);
                for (int i = 0; i < _config.CustomHotkeys.Count; i++)
                {
                    if (_config.CustomHotkeys[i].Id == id)
                    {
                        AppLauncher.LaunchOrActivate(_config.CustomHotkeys[i]);
                        break;
                    }
                }
            }
        }

        private void ExecuteBuiltInAction(string actionId)
        {
            if (actionId == BuiltInActionIds.WindowThreeQuarters)
            {
                WindowManager.ResizeForegroundWindow(0.75);
            }
            else if (actionId == BuiltInActionIds.WindowTwoThirds)
            {
                WindowManager.ResizeForegroundWindow(2.0 / 3.0);
            }
            else if (actionId == BuiltInActionIds.VolumeDown)
            {
                VolumeResult res = CoreAudioVolume.AdjustPercent(-4);
                if (res.Success && _config.ShowVolumeOsd)
                {
                    ShowVolumeOsd(res.Percent, res.IsMuted);
                }
            }
            else if (actionId == BuiltInActionIds.VolumeUp)
            {
                VolumeResult res = CoreAudioVolume.AdjustPercent(4);
                if (res.Success && _config.ShowVolumeOsd)
                {
                    ShowVolumeOsd(res.Percent, res.IsMuted);
                }
            }
        }

        private void ShowVolumeOsd(int percent, bool isMuted)
        {
            if (_volumeOsd == null)
            {
                _volumeOsd = new VolumeOsdWindow();
            }
            _volumeOsd.ShowVolume(percent, isMuted);
        }

        private void OnDispatcherUnhandledException(object sender, System.Windows.Threading.DispatcherUnhandledExceptionEventArgs e)
        {
            CleanupNativeResources();
        }

        private void OnDomainUnhandledException(object sender, UnhandledExceptionEventArgs e)
        {
            CleanupNativeResources();
        }

        private void OnProcessExit(object sender, EventArgs e)
        {
            CleanupNativeResources();
        }

        private void CleanupNativeResources()
        {
            try
            {
                if (_hotkeyManager != null)
                {
                    _hotkeyManager.Dispose();
                    _hotkeyManager = null;
                }
            }
            catch { }
            try
            {
                if (_trayService != null)
                {
                    _trayService.Dispose();
                    _trayService = null;
                }
            }
            catch { }
        }

        private void ExitApplication()
        {
            _isExiting = true;
            if (_wakeupEvent != null)
            {
                try { _wakeupEvent.Set(); } catch { }
                _wakeupEvent.Close();
                _wakeupEvent = null;
            }
            CleanupNativeResources();
            if (_volumeOsd != null)
            {
                _volumeOsd.Close();
                _volumeOsd = null;
            }
            if (_mainWindow != null)
            {
                _mainWindow.Close();
                _mainWindow = null;
            }
            ThemeService.Shutdown();
            if (_instanceMutex != null)
            {
                try { _instanceMutex.ReleaseMutex(); } catch { }
                _instanceMutex.Close();
                _instanceMutex = null;
            }
            Shutdown();
        }
    }
}
