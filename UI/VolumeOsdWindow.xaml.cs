using System;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Threading;
using GlobalHotkey.Native;

namespace GlobalHotkey.UI
{
    public partial class VolumeOsdWindow : Window
    {
        private readonly DispatcherTimer _hideTimer;

        public VolumeOsdWindow()
        {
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

            Rect workArea = SystemParameters.WorkArea;
            Left = workArea.Left + (workArea.Width - Width) / 2.0;
            Top = workArea.Bottom - Height - 28.0;

            if (!IsVisible)
            {
                Show();
            }

            double maxBarWidth = 132.0;
            BarFill.Width = isMuted ? 0.0 : (maxBarWidth * percent / 100.0);

            _hideTimer.Stop();
            _hideTimer.Start();
        }
    }
}
