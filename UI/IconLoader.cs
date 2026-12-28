using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Threading;
using System.Windows;
using System.Windows.Media;
using System.Windows.Threading;
using KeyVoke.Services;

namespace KeyVoke.UI
{
    // Each window owns its requests. Only bindings in realized templates ask for Source.
    internal sealed class AppIcon : INotifyPropertyChanged
    {
        private readonly IconLoader _loader;
        private readonly string _path, _target, _aumid;
        private readonly int _index;
        private bool _requested;
        private ImageSource _source;

        public AppIcon(IconLoader loader, string path, int index, string target, string aumid)
        {
            _loader = loader;
            _path = path;
            _index = index;
            _target = target;
            _aumid = aumid;
        }

        public event PropertyChangedEventHandler PropertyChanged;

        public ImageSource Source
        {
            get
            {
                if (!_requested)
                {
                    _requested = true;
                    _loader.Enqueue(this);
                }
                return _source;
            }
        }

        public Visibility FallbackVisibility
        {
            get { return _source == null ? Visibility.Visible : Visibility.Collapsed; }
        }

        internal ImageSource Extract()
        {
            var image = AppDiscoveryService.ExtractIconSource(_path, _index, _target);
            if (image == null && !string.IsNullOrEmpty(_aumid) &&
                !string.Equals(_target, "shell:AppsFolder\\" + _aumid, StringComparison.OrdinalIgnoreCase))
                image = AppDiscoveryService.ExtractShellItemIcon("shell:AppsFolder\\" + _aumid);
            return image;
        }

        internal void Complete(ImageSource source)
        {
            _source = source;
            var changed = PropertyChanged;
            if (changed == null) return;
            changed(this, new PropertyChangedEventArgs("Source"));
            changed(this, new PropertyChangedEventArgs("FallbackVisibility"));
        }
    }

    internal sealed class IconLoader
    {
        private readonly Dispatcher _dispatcher = Dispatcher.CurrentDispatcher;
        private readonly Queue<AppIcon> _pending = new Queue<AppIcon>();
        private bool _running;
        private bool _closed;

        public void Enqueue(AppIcon icon)
        {
            lock (_pending)
            {
                if (_closed) return;
                _pending.Enqueue(icon);
                if (_running)
                {
                    Monitor.Pulse(_pending);
                    return;
                }
                var thread = new Thread(Drain) { IsBackground = true };
                thread.SetApartmentState(ApartmentState.STA);
                thread.Start();
                _running = true;
            }
        }

        public void Close()
        {
            lock (_pending)
            {
                _closed = true;
                _pending.Clear();
                Monitor.Pulse(_pending);
            }
        }

        private void Drain()
        {
            while (true)
            {
                AppIcon icon;
                lock (_pending)
                {
                    // Reuse the STA across short bursts of scrolling. No idle worker in the tray.
                    if (!_closed && _pending.Count == 0) Monitor.Wait(_pending, 300);
                    if (_pending.Count == 0)
                    {
                        _running = false;
                        return;
                    }
                    icon = _pending.Dequeue();
                }

                // All extraction paths return frozen WPF images or null.
                var source = icon.Extract();
                if (source != null && !_dispatcher.HasShutdownStarted)
                    _dispatcher.BeginInvoke(DispatcherPriority.Background, new Action(delegate
                    {
                        if (!_closed) icon.Complete(source);
                    }));
            }
        }
    }
}
