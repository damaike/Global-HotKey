using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;
using KeyVoke.Models;

namespace KeyVoke.Services
{
    public class TrayService : IDisposable
    {
        private NotifyIcon _notifyIcon;
        private ToolStripMenuItem _pauseItem;
        private ToolStripMenuItem _autoStartItem;
        private Icon _activeIcon;
        private Icon _pausedIcon;

        public event EventHandler OpenRequested;
        public event EventHandler ToggleWindowRequested;
        public event EventHandler TogglePauseRequested;
        public event EventHandler ToggleAutoStartRequested;
        public event EventHandler ExitRequested;

        public TrayService()
        {
            _activeIcon = CreateAppIcon(false);
            _pausedIcon = CreateAppIcon(true);

            var menu = new ContextMenuStrip();

            var openItem = new ToolStripMenuItem(AppBranding.T("打开设置", "Open Settings"));
            openItem.Font = new Font(openItem.Font, FontStyle.Bold);
            openItem.Click += delegate { Raise(OpenRequested); };

            _pauseItem = new ToolStripMenuItem(AppBranding.T("暂停全局快捷键", "Pause Global Hotkeys"));
            _pauseItem.CheckOnClick = false;
            _pauseItem.Click += delegate { Raise(TogglePauseRequested); };

            _autoStartItem = new ToolStripMenuItem(AppBranding.T("开机自启动", "Start with Windows"));
            _autoStartItem.CheckOnClick = false;
            _autoStartItem.Click += delegate { Raise(ToggleAutoStartRequested); };

            var exitItem = new ToolStripMenuItem(AppBranding.T("退出", "Exit"));
            exitItem.Click += delegate { Raise(ExitRequested); };

            menu.Items.Add(openItem);
            menu.Items.Add(new ToolStripSeparator());
            menu.Items.Add(_pauseItem);
            menu.Items.Add(_autoStartItem);
            menu.Items.Add(new ToolStripSeparator());
            menu.Items.Add(exitItem);

            _notifyIcon = new NotifyIcon
            {
                Icon = _activeIcon,
                Text = AppBranding.DisplayName,
                Visible = true,
                ContextMenuStrip = menu
            };

            _notifyIcon.MouseClick += delegate(object sender, MouseEventArgs e)
            {
                if (e.Button == MouseButtons.Left)
                {
                    Raise(ToggleWindowRequested);
                }
            };
        }

        public void UpdateState(bool isPaused, bool isAutoStart)
        {
            if (_notifyIcon == null) return;
            _pauseItem.Checked = isPaused;
            _autoStartItem.Checked = isAutoStart;
            _notifyIcon.Icon = isPaused ? _pausedIcon : _activeIcon;
            string pausedSuffix = AppBranding.IsSimplifiedChinese ? " (已暂停)" : " (Paused)";
            _notifyIcon.Text = isPaused ? (AppBranding.DisplayName + pausedSuffix) : AppBranding.DisplayName;
        }

        public void ShowBalloon(string title, string message)
        {
            if (_notifyIcon != null)
            {
                _notifyIcon.ShowBalloonTip(2000, title, message, ToolTipIcon.Info);
            }
        }

        private void Raise(EventHandler handler)
        {
            if (handler != null) handler(this, EventArgs.Empty);
        }

        public static Icon CreateAppIcon(bool paused)
        {
            using (var bmp = new Bitmap(32, 32))
            using (var g = Graphics.FromImage(bmp))
            {
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.Clear(Color.Transparent);

                Color bgTop = paused ? Color.FromArgb(120, 130, 145) : Color.FromArgb(59, 130, 246);
                Color bgBottom = paused ? Color.FromArgb(90, 98, 110) : Color.FromArgb(37, 99, 235);

                using (var path = CreateRoundedRect(new RectangleF(2, 2, 28, 28), 7f))
                using (var brush = new LinearGradientBrush(new Point(0, 0), new Point(32, 32), bgTop, bgBottom))
                {
                    g.FillPath(brush, path);
                }

                // Crisp lightning bolt glyph representing instant hotkey launch
                PointF[] bolt = new PointF[]
                {
                    new PointF(18.2f, 6.5f),
                    new PointF(10.0f, 17.5f),
                    new PointF(15.6f, 17.5f),
                    new PointF(13.8f, 25.5f),
                    new PointF(22.0f, 14.5f),
                    new PointF(16.4f, 14.5f)
                };

                using (var glyphBrush = new SolidBrush(Color.White))
                {
                    g.FillPolygon(glyphBrush, bolt);
                }

                IntPtr hIcon = bmp.GetHicon();
                try
                {
                    using (Icon temp = Icon.FromHandle(hIcon))
                    {
                        return (Icon)temp.Clone();
                    }
                }
                finally
                {
                    KeyVoke.Native.Win32.DestroyIcon(hIcon);
                }
            }
        }

        private static GraphicsPath CreateRoundedRect(RectangleF bounds, float radius)
        {
            float d = radius * 2;
            var path = new GraphicsPath();
            path.AddArc(bounds.X, bounds.Y, d, d, 180, 90);
            path.AddArc(bounds.Right - d, bounds.Y, d, d, 270, 90);
            path.AddArc(bounds.Right - d, bounds.Bottom - d, d, d, 0, 90);
            path.AddArc(bounds.X, bounds.Bottom - d, d, d, 90, 90);
            path.CloseFigure();
            return path;
        }

        public void Dispose()
        {
            if (_notifyIcon != null)
            {
                _notifyIcon.Visible = false;
                _notifyIcon.Dispose();
                _notifyIcon = null;
            }
            if (_activeIcon != null)
            {
                _activeIcon.Dispose();
                _activeIcon = null;
            }
            if (_pausedIcon != null)
            {
                _pausedIcon.Dispose();
                _pausedIcon = null;
            }
        }
    }
}
