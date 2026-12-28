using System;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Threading;
using KeyVoke.Native;

namespace KeyVoke.UI
{
    public partial class VolumeOsdWindow : Window
    {
        private readonly DispatcherTimer _hideTimer;

        public VolumeOsdWindow()
        {
            Services.ThemeService.EnsureInitialized();
            InitializeComponent();
            _hideTimer = new DispatcherTimer();
            _hideTimer.Interval = TimeSpan.FromMilliseconds(1100);
            _hideTimer.Tick += delegate
            {
                _hideTimer.Stop();
                Hide();
            };

            SourceInitialized += delegate
            {
                IntPtr hwnd = new WindowInteropHelper(this).Handle;
                int ex = Win32.GetWindowLong(hwnd, Win32.GWL_EXSTYLE);
                Win32.SetWindowLong(hwnd, Win32.GWL_EXSTYLE,
                    ex | Win32.WS_EX_TOOLWINDOW | Win32.WS_EX_TRANSPARENT | Win32.WS_EX_NOACTIVATE);
            };
        }

        public void ShowVolume(int percent, bool isMuted)
        {
            if (percent < 0) percent = 0;
            if (percent > 100) percent = 100;

            SpeakerIcon.Text = (isMuted || percent == 0) ? "\uE74F" : (percent < 50 ? "\uE993" : "\uE767");
            PercentText.Text = isMuted ? "静音" : (percent + "%");

            if (!IsVisible)
            {
                Show();
            }

            PositionOnActiveMonitor();

            double maxBarWidth = 132.0;
            BarFill.Width = isMuted ? 0.0 : (maxBarWidth * percent / 100.0);

            _hideTimer.Stop();
            _hideTimer.Start();
        }

        private void PositionOnActiveMonitor()
        {
            IntPtr osdHwnd = new WindowInteropHelper(this).Handle;
            IntPtr hMonitor = IntPtr.Zero;

            IntPtr fgWnd = Win32.GetForegroundWindow();
            if (fgWnd != IntPtr.Zero && fgWnd != osdHwnd && Win32.IsWindow(fgWnd))
            {
                hMonitor = Win32.MonitorFromWindow(fgWnd, Win32.MONITOR_DEFAULTTONEAREST);
            }

            if (hMonitor == IntPtr.Zero)
            {
                Win32.POINT pt;
                if (Win32.GetCursorPos(out pt))
                {
                    hMonitor = Win32.MonitorFromPoint(pt, Win32.MONITOR_DEFAULTTONEAREST);
                }
            }

            if (hMonitor != IntPtr.Zero && osdHwnd != IntPtr.Zero)
            {
                Win32.MONITORINFO mi = new Win32.MONITORINFO();
                mi.cbSize = Marshal.SizeOf(typeof(Win32.MONITORINFO));
                Win32.RECT winRect;
                if (Win32.GetMonitorInfo(hMonitor, ref mi) && Win32.GetWindowRect(osdHwnd, out winRect) && winRect.Width > 0 && winRect.Height > 0)
                {
                    Win32.RECT work = mi.rcWork;
                    double scale = winRect.Height / Height;
                    int bottomMargin = (int)Math.Round(28.0 * (scale > 0 ? scale : 1.0));
                    int x = work.Left + (work.Width - winRect.Width) / 2;
                    int y = work.Bottom - winRect.Height - bottomMargin;
                    Win32.SetWindowPos(osdHwnd, IntPtr.Zero, x, y, 0, 0,
                        Win32.SWP_NOSIZE | Win32.SWP_NOZORDER | Win32.SWP_NOACTIVATE);
                    return;
                }
            }

            Rect workArea = SystemParameters.WorkArea;
            Left = workArea.Left + (workArea.Width - Width) / 2.0;
            Top = workArea.Bottom - Height - 28.0;
        }
    }
}
