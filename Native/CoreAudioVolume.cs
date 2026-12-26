using System;
using System.Runtime.InteropServices;

namespace GlobalHotkey.Native
{
    public struct VolumeResult
    {
        public bool Success;
        public int Percent;
        public bool IsMuted;
    }

    public static class CoreAudioVolume
    {
        private const int eRender = 0;
        private const int eMultimedia = 1;
        private const uint CLSCTX_ALL = 23;

        [ComImport]
        [Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")]
        private class MMDeviceEnumeratorComObject
        {
        }

        [ComImport]
        [Guid("A95664D2-9614-4F35-A746-DE8DB63617E6")]
        [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        private interface IMMDeviceEnumerator
        {
            [PreserveSig]
            int EnumAudioEndpoints(int dataFlow, uint dwStateMask, out IntPtr ppDevices);
            [PreserveSig]
            int GetDefaultAudioEndpoint(int dataFlow, int role, out IMMDevice ppEndpoint);
        }

        [ComImport]
        [Guid("D666063F-1587-4E43-81F1-B948E807363F")]
        [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        private interface IMMDevice
        {
            [PreserveSig]
            int Activate(ref Guid iid, uint dwClsCtx, IntPtr pActivationParams, [MarshalAs(UnmanagedType.IUnknown)] out object ppInterface);
        }

        [ComImport]
        [Guid("5CDF2C82-841E-4546-9722-0CF74078229A")]
        [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        private interface IAudioEndpointVolume
        {
            [PreserveSig]
            int RegisterControlChangeNotify(IntPtr pNotify);
            [PreserveSig]
            int UnregisterControlChangeNotify(IntPtr pNotify);
            [PreserveSig]
            int GetChannelCount(out uint pnChannelCount);
            [PreserveSig]
            int SetMasterVolumeLevel(float fLevelDB, ref Guid pguidEventContext);
            [PreserveSig]
            int SetMasterVolumeLevelScalar(float fLevel, ref Guid pguidEventContext);
            [PreserveSig]
            int GetMasterVolumeLevel(out float pfLevelDB);
            [PreserveSig]
            int GetMasterVolumeLevelScalar(out float pfLevel);
            [PreserveSig]
            int SetChannelVolumeLevel(uint nChannel, float fLevelDB, ref Guid pguidEventContext);
            [PreserveSig]
            int SetChannelVolumeLevelScalar(uint nChannel, float fLevel, ref Guid pguidEventContext);
            [PreserveSig]
            int GetChannelVolumeLevel(uint nChannel, out float pfLevelDB);
            [PreserveSig]
            int GetChannelVolumeLevelScalar(uint nChannel, out float pfLevel);
            [PreserveSig]
            int SetMute([MarshalAs(UnmanagedType.Bool)] bool bMute, ref Guid pguidEventContext);
            [PreserveSig]
            int GetMute([MarshalAs(UnmanagedType.Bool)] out bool pbMute);
        }

        public static VolumeResult AdjustPercent(int deltaPercent)
        {
            var result = new VolumeResult();
            IMMDeviceEnumerator enumerator = null;
            IMMDevice device = null;
            IAudioEndpointVolume endpoint = null;

            try
            {
                enumerator = (IMMDeviceEnumerator)new MMDeviceEnumeratorComObject();
                int hr = enumerator.GetDefaultAudioEndpoint(eRender, eMultimedia, out device);
                if (hr != 0 || device == null) return result;

                Guid iid = new Guid("5CDF2C82-841E-4546-9722-0CF74078229A");
                object obj;
                hr = device.Activate(ref iid, CLSCTX_ALL, IntPtr.Zero, out obj);
                if (hr != 0 || obj == null) return result;

                endpoint = (IAudioEndpointVolume)obj;

                float currentScalar;
                hr = endpoint.GetMasterVolumeLevelScalar(out currentScalar);
                if (hr != 0) return result;

                bool muted;
                endpoint.GetMute(out muted);

                int currentPercent = (int)Math.Round(currentScalar * 100.0);
                int targetPercent = currentPercent + deltaPercent;
                if (targetPercent < 0) targetPercent = 0;
                if (targetPercent > 100) targetPercent = 100;

                Guid ctx = Guid.Empty;
                if (deltaPercent > 0 && muted)
                {
                    endpoint.SetMute(false, ref ctx);
                    muted = false;
                }

                float targetScalar = targetPercent / 100.0f;
                endpoint.SetMasterVolumeLevelScalar(targetScalar, ref ctx);

                result.Success = true;
                result.Percent = targetPercent;
                result.IsMuted = muted;
                return result;
            }
            catch
            {
                return result;
            }
            finally
            {
                if (endpoint != null) Marshal.ReleaseComObject(endpoint);
                if (device != null) Marshal.ReleaseComObject(device);
                if (enumerator != null) Marshal.ReleaseComObject(enumerator);
            }
        }
    }
}
