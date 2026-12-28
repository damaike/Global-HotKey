using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
using KeyVoke;
using KeyVoke.Models;
using KeyVoke.Services;
using KeyVoke.UI;

// Run both builds in separate processes. Never start the tray, register hotkeys or write settings.
static class Measure
{
    sealed class TestApp : App
    {
        protected override void OnStartup(StartupEventArgs e) { }
    }

    [DllImport("user32.dll")]
    static extern IntPtr SendMessage(IntPtr hwnd, int message, IntPtr wParam, IntPtr lParam);

    static object Field(object owner, string name)
    {
        return owner.GetType().GetField(name, BindingFlags.Instance | BindingFlags.NonPublic).GetValue(owner);
    }

    static void CheckHotkeyMessage(HotkeyManager manager, CustomHotkeyEntry entry)
    {
        if (typeof(HotkeyManager).GetField("_window", BindingFlags.Instance | BindingFlags.NonPublic) == null)
            return; // Original version uses a WPF HwndSource.
        var window = Field(manager, "_window");
        var handle = (IntPtr)window.GetType().GetProperty("Handle").GetValue(window, null);
        var actions = (System.Collections.IDictionary)Field(manager, "_registered");
        var action = Activator.CreateInstance(typeof(HotkeyTriggeredEventArgs),
            BindingFlags.Instance | BindingFlags.NonPublic, null, new object[] { null, entry }, null);
        actions[1000] = action;
        int calls = 0;
        manager.HotkeyTriggered += delegate(object sender, HotkeyTriggeredEventArgs e) {
            if (e.Tag == "custom:" + entry.Id && ReferenceEquals(e, action)) ++calls;
        };
        SendMessage(handle, 0x312, new IntPtr(1000), IntPtr.Zero);
        actions.Clear();
        SendMessage(handle, 0x312, new IntPtr(1000), IntPtr.Zero);
        if (calls != 1) throw new Exception("WM_HOTKEY routing failed");
    }

    static T FindChild<T>(DependencyObject root) where T : DependencyObject
    {
        if (root is T) return (T)root;
        for (int i = 0; i < VisualTreeHelper.GetChildrenCount(root); ++i)
        {
            var child = FindChild<T>(VisualTreeHelper.GetChild(root, i));
            if (child != null) return child;
        }
        return null;
    }

    static void CheckIcon(ItemsControl list)
    {
        var image = FindChild<Image>(list.ItemContainerGenerator.ContainerFromIndex(0));
        var timer = Stopwatch.StartNew();
        while (image.Source == null && timer.ElapsedMilliseconds < 3000)
        {
            Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(delegate { }));
            Thread.Sleep(5);
        }
        if (image.Source == null || !image.Source.IsFrozen) throw new Exception("Icon loading failed");
    }

    static void Benchmark(string name, int count, Action run)
    {
        run();
        var timer = new Stopwatch();
        var times = new double[5];
        var bytes = new long[5];
        for (int i = 0; i < times.Length; ++i)
        {
            long start = GC.GetAllocatedBytesForCurrentThread();
            timer.Restart();
            for (int j = 0; j < count; ++j) run();
            timer.Stop();
            bytes[i] = (GC.GetAllocatedBytesForCurrentThread() - start) / count;
            times[i] = timer.Elapsed.TotalMilliseconds / count;
        }
        Array.Sort(times);
        Array.Sort(bytes);
        Console.WriteLine("{0,-32} {1,10:F4} ms  {2,10} B/op", name, times[2], bytes[2]);
    }

    static void CheckImport()
    {
        var catalog = new List<DiscoverableApp>();
        var yaml = new System.Text.StringBuilder("custom_hotkeys:\n");
        for (int i = 0; i < 1000; ++i)
        {
            string name = "App " + i;
            catalog.Add(new DiscoverableApp { Name = name, Kind = TargetKinds.StartMenu, Target = "desktop" + i });
            catalog.Add(new DiscoverableApp { Name = name, Kind = TargetKinds.EdgePwa, Target = "pwa" + i });
            yaml.AppendLine("  - name: " + name + (i % 2 == 0 ? " PWA" : ""));
            yaml.AppendLine("    kind: PWA");
            yaml.AppendLine("    hotkey: Ctrl + F1");
        }
        string path = Path.GetTempFileName();
        try
        {
            File.WriteAllText(path, yaml.ToString());
            Benchmark("YAML match (1000 of 2000)", 1, delegate {
                var config = AppConfig.CreateDefault();
                var summary = ConfigService.ImportFromYamlFile(path, config, catalog);
                if (summary.CustomMatched != 1000 || config.CustomHotkeys[0].Target != "pwa0" ||
                    config.CustomHotkeys[999].Target != "pwa999") throw new Exception("Incorrect PWA preference");
            });
            File.WriteAllText(path, "built_in_actions:\n  - action_id: VolumeUp\n    enabled: false\n" +
                "    hotkey: Ctrl + F2\ncustom_hotkeys:\n  - name: \"File #1\"\n    kind: File\n" +
                "    target: 'C:\\File #1.txt'\n    enabled: false\n    hotkey: Alt + Shift + W\n" +
                "  - name: missing\n  - name: App 0\n    kind: StartMenu\n");
            var mixed = AppConfig.CreateDefault();
            var imported = ConfigService.ImportFromYamlFile(path, mixed, catalog);
            if (imported.BuiltInUpdated != 1 || mixed.BuiltInActions[3].Enabled ||
                mixed.BuiltInActions[3].Hotkey.VirtualKey != 0x71 || imported.UnmatchedApps.Count != 1 ||
                mixed.CustomHotkeys.Count != 2 || mixed.CustomHotkeys[0].Target != @"C:\File #1.txt" ||
                mixed.CustomHotkeys[0].Enabled || mixed.CustomHotkeys[0].Hotkey.VirtualKey != 'W' ||
                mixed.CustomHotkeys[1].Target != "desktop0") throw new Exception("Mixed import failed");
        }
        finally { File.Delete(path); }
    }

    static void SetField(Type type, object instance, string name, object value)
    {
        type.GetField(name, BindingFlags.Instance | BindingFlags.Static | BindingFlags.NonPublic)
            .SetValue(instance, value);
    }

    [STAThread]
    static void Main()
    {
        try { Run(); }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex);
            Environment.ExitCode = 1;
        }
    }

    static void Run()
    {
        var app = new TestApp { ShutdownMode = ShutdownMode.OnExplicitShutdown };
        // The original build loads these dictionaries at startup, before the window exists.
        if (typeof(ThemeService).GetMethod("EnsureInitialized") == null)
        {
            foreach (string name in new[] { "Themes/LightTheme", "Styles/Controls" })
                app.Resources.MergedDictionaries.Add(new ResourceDictionary {
                    Source = new Uri("/KeyVoke;component/UI/" + name + ".xaml", UriKind.Relative)
                });
        }
        int icons = 0;
        List<DiscoverableApp> apps = null;
        Benchmark("Local discovery", 1, delegate { apps = AppDiscoveryService.DiscoverAll(); });
        var icon = typeof(DiscoverableApp).GetProperty("Icon");
        if (icon != null) foreach (var item in apps) if (icon.GetValue(item, null) != null) ++icons;
        Console.WriteLine("Discovered {0} apps, {1} eager icons", apps.Count, icons);

        var config = AppConfig.CreateDefault();
        for (int i = 0; i < 20; ++i)
            config.CustomHotkeys.Add(new CustomHotkeyEntry { Name = "App " + i, Target = typeof(App).Assembly.Location });
        using (var hotkeys = new HotkeyManager())
        {
            SetField(typeof(App), app, "_hotkeyManager", hotkeys);
            SetField(typeof(App), app, "_config", config);
            CheckHotkeyMessage(hotkeys, config.CustomHotkeys[0]);
            var window = new MainWindow(app);
            var panel = (FrameworkElement)window.Content;
            var size = new Size(780, 640);
            window.Content = null;
            using (var source = new HwndSource(new HwndSourceParameters("layout", 780, 640) { WindowStyle = 0 }))
            {
                source.RootVisual = panel;
                Action refresh = delegate {
                    window.RefreshView();
                    panel.Measure(size);
                    panel.Arrange(new Rect(size));
                    panel.UpdateLayout();
                };
                refresh();
                var list = (ItemsControl)window.FindName("CustomHotkeysList");
                CheckIcon(list);
                Benchmark("Unchanged refresh + layout (20)", 10, refresh);
                if (list.Items.Count != 20 || list.ItemContainerGenerator.ContainerFromIndex(19) == null)
                    throw new Exception("Missing rows");
                var invalidate = typeof(MainWindow).GetMethod("InvalidateRows");
                Action markDirty = invalidate == null ? (Action)delegate { } :
                    (Action)Delegate.CreateDelegate(typeof(Action), window, invalidate);
                Benchmark("Changed refresh + layout (20)", 10, delegate {
                    var entry = config.CustomHotkeys[0];
                    entry.Enabled = !entry.Enabled;
                    markDirty();
                    refresh();
                });
                var first = (DependencyObject)list.ItemContainerGenerator.ContainerFromIndex(0);
                if (FindChild<CheckBox>(first).IsChecked != config.CustomHotkeys[0].Enabled)
                    throw new Exception("Stale enabled state");
                config.CustomHotkeys.RemoveAt(0);
                markDirty();
                refresh();
                if (list.Items.Count != 19) throw new Exception("Stale rows");
            }
        }

        var catalog = new List<DiscoverableApp>();
        string[] names = { "长江证券", "Visual Studio Code", "通达信", "PowerToys", "Photo Editor", "Tell Dax Xany", "记事本", "Notepad" };
        for (int i = 0; i < 1000; ++i)
        {
            string name = names[i % names.Length] + " " + i;
            catalog.Add(new DiscoverableApp {
                Name = name, Target = "app" + i, IconPath = typeof(App).Assembly.Location,
                Kind = i % 4 == 0 ? TargetKinds.ChromePwa : i % 4 == 1 ? TargetKinds.EdgePwa : TargetKinds.StartMenu,
                ExecutablePath = @"C:\Apps\example" + i + ".exe",
                SearchTokens = PinyinMatcher.BuildSearchTokens(name)
            });
        }
        catalog.Sort((a, b) => StringComparer.CurrentCultureIgnoreCase.Compare(a.Name, b.Name));
        SetField(typeof(EditHotkeyDialog), null, "_cachedApps", catalog);
        var dialog = new EditHotkeyDialog(null, null);
        typeof(EditHotkeyDialog).GetMethod("LoadDiscoveredApps", BindingFlags.Instance | BindingFlags.NonPublic)
            .Invoke(dialog, new object[] { false });
        var box = (TextBox)dialog.FindName("SearchBox");
        var results = (ListBox)dialog.FindName("AppListBox");
        int n = 0;
        Benchmark("Distinct search (1000)", 30, delegate { box.Text = "example" + (++n); });
        string[] keys = { "t", "td", "tdx", "td", "t", "", "z", "zj", "" };
        Benchmark("Type + backspace (9 edits)", 3, delegate {
            foreach (string key in keys)
            {
                box.Text = key;
                if ((key == "tdx" && results.Items.Count != 250) ||
                    (key == "zj" && results.Items.Count != 125) ||
                    (key == "" && results.Items.Count != catalog.Count))
                    throw new Exception("Wrong search result for " + key);
            }
        });

        box.Text = "c j";
        if (results.Items.Count != 125) throw new Exception("Polyphonic initials failed");
        box.Text = "vs";
        box.Text = "vsc";
        if (results.Items.Count != 125) throw new Exception("Prefix filtering failed");
        box.Text = "example123.exe";
        if (results.Items.Count != 1) throw new Exception("Subtitle lookup failed");
        box.Text = "";
        var apply = typeof(EditHotkeyDialog).GetMethod("ApplyAppFilter", BindingFlags.NonPublic | BindingFlags.Instance);
        ((RadioButton)dialog.FindName("FilterPwaRadio")).IsChecked = true;
        apply.Invoke(dialog, null);
        if (results.Items.Count != 500) throw new Exception("PWA category failed");
        ((RadioButton)dialog.FindName("FilterAllRadio")).IsChecked = true;
        apply.Invoke(dialog, null);
        if (results.Items.Count != 1000) throw new Exception("Stale category");
        var picker = (FrameworkElement)dialog.Content;
        dialog.Content = null;
        using (var source = new HwndSource(new HwndSourceParameters("picker", 560, 610) { WindowStyle = 0 }))
        {
            source.RootVisual = picker;
            picker.Measure(new Size(560, 610));
            picker.Arrange(new Rect(0, 0, 560, 610));
            picker.UpdateLayout();
            if (results.ItemContainerGenerator.ContainerFromIndex(999) != null)
                throw new Exception("Virtualization failed");
            if (icon == null) CheckIcon(results);
        }
        dialog.Close();
        CheckImport();
        Console.WriteLine("Checks passed.");
    }
}
