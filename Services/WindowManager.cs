using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using GlobalHotkey.Native;

namespace GlobalHotkey.Services
{
    public static class WindowManager
    {
        private class SavedWindowState
        {
            public Win32.RECT OriginalRect;
            public bool WasMaximized;
            public bool HasPlacement;
            public Win32.WINDOWPLACEMENT OriginalPlacement;
            public double AppliedFraction;
            public Win32.RECT AppliedRect;
        }

        private static readonly Dictionary<IntPtr, SavedWindowState> SavedStates = new Dictionary<IntPtr, SavedWindowState>();

        private static readonly string[] IgnoredClasses = new string[]
        {
            "Progman",
            "WorkerW",
            "Shell_TrayWnd",
            "Shell_SecondaryTrayWnd",
            "NotifyIconOverflowWindow",
            "TopLevelWindowForOverflowXamlIsland",
            "Windows.UI.Core.CoreWindow",
            "TaskListThumbnailWnd"
        };

        public static bool ResizeForegroundWindow(double widthFraction)
        {
            IntPtr hWnd = Win32.GetForegroundWindow();
            if (hWnd == IntPtr.Zero || !Win32.IsWindow(hWnd))
            {
                return false;
            }

            string cls = Win32.GetWindowClassName(hWnd);
            for (int i = 0; i < IgnoredClasses.Length; i++)
            {
                if (string.Equals(cls, IgnoredClasses[i], StringComparison.OrdinalIgnoreCase))
                {
                    return false;
                }
            }

            // Skip fixed-size / non-resizable windows (dialogs without WS_THICKFRAME)
            int style = Win32.GetWindowLong(hWnd, Win32.GWL_STYLE);
            if ((style & Win32.WS_THICKFRAME) == 0)
            {
                return false;
            }

            PruneClosedWindows();

            bool isCurrentlyZoomed = Win32.IsZoomed(hWnd);
            Win32.RECT currentRect;
            bool hasCurrentRect = Win32.GetWindowRect(hWnd, out currentRect);

            SavedWindowState saved;
            bool hasSaved = SavedStates.TryGetValue(hWnd, out saved);
            bool stillAtSnappedPosition = hasSaved && !isCurrentlyZoomed && hasCurrentRect && RectsApproximatelyEqual(currentRect, saved.AppliedRect, 16);

            // Second press of the same resize shortcut -> restore original size and position
            if (stillAtSnappedPosition && Math.Abs(saved.AppliedFraction - widthFraction) < 0.005)
            {
                SavedStates.Remove(hWnd);
                return RestoreWindow(hWnd, saved);
            }

            // Capture original state only if not switching directly between 3/4 and 2/3 snap
            SavedWindowState stateToStore;
            if (stillAtSnappedPosition)
            {
                stateToStore = saved;
            }
            else
            {
                stateToStore = CaptureWindowState(hWnd, isCurrentlyZoomed, currentRect);
            }

            if (Win32.IsIconic(hWnd) || isCurrentlyZoomed)
            {
                Win32.ShowWindow(hWnd, Win32.SW_RESTORE);
            }

            IntPtr hMonitor = Win32.MonitorFromWindow(hWnd, Win32.MONITOR_DEFAULTTONEAREST);
            if (hMonitor == IntPtr.Zero) return false;

            Win32.MONITORINFO mi = new Win32.MONITORINFO();
            mi.cbSize = Marshal.SizeOf(typeof(Win32.MONITORINFO));
            if (!Win32.GetMonitorInfo(hMonitor, ref mi))
            {
                return false;
            }

            Win32.RECT work = mi.rcWork;
            int visibleWidth = (int)Math.Round(work.Width * widthFraction);
            int visibleHeight = work.Height;
            int visibleLeft = work.Left + (work.Width - visibleWidth) / 2;
            int visibleTop = work.Top;

            int borderLeft = 0;
            int borderTop = 0;
            int borderRight = 0;
            int borderBottom = 0;

            Win32.RECT winRect;
            Win32.RECT frameRect;
            if (Win32.GetWindowRect(hWnd, out winRect) &&
                Win32.DwmGetWindowAttribute(hWnd, Win32.DWMWA_EXTENDED_FRAME_BOUNDS, out frameRect, Marshal.SizeOf(typeof(Win32.RECT))) == 0)
            {
                borderLeft = ClampBorder(frameRect.Left - winRect.Left);
                borderTop = ClampBorder(frameRect.Top - winRect.Top);
                borderRight = ClampBorder(winRect.Right - frameRect.Right);
                borderBottom = ClampBorder(winRect.Bottom - frameRect.Bottom);
            }

            int x = visibleLeft - borderLeft;
            int y = visibleTop - borderTop;
            int w = visibleWidth + borderLeft + borderRight;
            int h = visibleHeight + borderTop + borderBottom;

            bool ok = Win32.SetWindowPos(
                hWnd,
                IntPtr.Zero,
                x,
                y,
                w,
                h,
                Win32.SWP_NOZORDER | Win32.SWP_NOACTIVATE);

            if (ok)
            {
                Win32.RECT appliedRect;
                if (!Win32.GetWindowRect(hWnd, out appliedRect))
                {
                    appliedRect = new Win32.RECT { Left = x, Top = y, Right = x + w, Bottom = y + h };
                }
                stateToStore.AppliedFraction = widthFraction;
                stateToStore.AppliedRect = appliedRect;
                SavedStates[hWnd] = stateToStore;
            }

            return ok;
        }

        private static SavedWindowState CaptureWindowState(IntPtr hWnd, bool isZoomed, Win32.RECT currentRect)
        {
            var state = new SavedWindowState
            {
                WasMaximized = isZoomed,
                OriginalRect = currentRect
            };

            var wp = new Win32.WINDOWPLACEMENT();
            wp.length = Marshal.SizeOf(typeof(Win32.WINDOWPLACEMENT));
            if (Win32.GetWindowPlacement(hWnd, ref wp))
            {
                state.HasPlacement = true;
                state.OriginalPlacement = wp;
            }

            return state;
        }

        private static bool RestoreWindow(IntPtr hWnd, SavedWindowState saved)
        {
            if (saved.WasMaximized && saved.HasPlacement)
            {
                Win32.WINDOWPLACEMENT wp = saved.OriginalPlacement;
                wp.length = Marshal.SizeOf(typeof(Win32.WINDOWPLACEMENT));
                wp.showCmd = Win32.SW_MAXIMIZE;
                return Win32.SetWindowPlacement(hWnd, ref wp);
            }

            if (saved.OriginalRect.Width > 0 && saved.OriginalRect.Height > 0)
            {
                Win32.SetWindowPos(
                    hWnd,
                    IntPtr.Zero,
                    saved.OriginalRect.Left,
                    saved.OriginalRect.Top,
                    saved.OriginalRect.Width,
                    saved.OriginalRect.Height,
                    Win32.SWP_NOZORDER | Win32.SWP_NOACTIVATE);
            }

            if (saved.WasMaximized)
            {
                return Win32.ShowWindow(hWnd, Win32.SW_MAXIMIZE);
            }

            return true;
        }

        private static bool RectsApproximatelyEqual(Win32.RECT a, Win32.RECT b, int tolerance)
        {
            return Math.Abs(a.Left - b.Left) <= tolerance &&
                   Math.Abs(a.Top - b.Top) <= tolerance &&
                   Math.Abs(a.Right - b.Right) <= tolerance &&
                   Math.Abs(a.Bottom - b.Bottom) <= tolerance;
        }

        private static void PruneClosedWindows()
        {
            if (SavedStates.Count == 0) return;
            var toRemove = new List<IntPtr>();
            foreach (IntPtr hwnd in SavedStates.Keys)
            {
                if (!Win32.IsWindow(hwnd))
                {
                    toRemove.Add(hwnd);
                }
            }
            for (int i = 0; i < toRemove.Count; i++)
            {
                SavedStates.Remove(toRemove[i]);
            }
        }

        private static int ClampBorder(int value)
        {
            if (value < 0) return 0;
            if (value > 32) return 32;
            return value;
        }
    }
}
