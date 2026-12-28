using System;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Text;

namespace KeyVoke.Native
{
    public class ShellLinkInfo
    {
        public string TargetPath { get; set; }
        public string Arguments { get; set; }
        public string WorkingDirectory { get; set; }
        public string IconLocation { get; set; }
        public int IconIndex { get; set; }
        public string AppUserModelId { get; set; }
    }

    public static class ShellLinkReader
    {
        [ComImport]
        [Guid("00021401-0000-0000-C000-000000000046")]
        private class ShellLinkComObject
        {
        }

        [ComImport]
        [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        [Guid("000214F9-0000-0000-C000-000000000046")]
        private interface IShellLinkW
        {
            void GetPath([Out, MarshalAs(UnmanagedType.LPArray, ArraySubType = UnmanagedType.U2, SizeParamIndex = 1)] char[] pszFile, int cchMaxPath, IntPtr pfd, uint fFlags);
            void GetIDList(out IntPtr ppidl);
            void SetIDList(IntPtr pidl);
            void GetDescription([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder pszName, int cchMaxName);
            void SetDescription([MarshalAs(UnmanagedType.LPWStr)] string pszName);
            void GetWorkingDirectory([Out, MarshalAs(UnmanagedType.LPArray, ArraySubType = UnmanagedType.U2, SizeParamIndex = 1)] char[] pszDir, int cchMaxPath);
            void SetWorkingDirectory([MarshalAs(UnmanagedType.LPWStr)] string pszDir);
            void GetArguments([Out, MarshalAs(UnmanagedType.LPArray, ArraySubType = UnmanagedType.U2, SizeParamIndex = 1)] char[] pszArgs, int cchMaxPath);
            void SetArguments([MarshalAs(UnmanagedType.LPWStr)] string pszArgs);
            void GetHotkey(out ushort pwHotkey);
            void SetHotkey(ushort wHotkey);
            void GetShowCmd(out int piShowCmd);
            void SetShowCmd(int iShowCmd);
            void GetIconLocation([Out, MarshalAs(UnmanagedType.LPArray, ArraySubType = UnmanagedType.U2, SizeParamIndex = 1)] char[] pszIconPath, int cchIconPath, out int piIcon);
            void SetIconLocation([MarshalAs(UnmanagedType.LPWStr)] string pszIconPath, int iIcon);
            void SetRelativePath([MarshalAs(UnmanagedType.LPWStr)] string pszPathRel, uint dwReserved);
            void Resolve(IntPtr hwnd, uint fFlags);
            void SetPath([MarshalAs(UnmanagedType.LPWStr)] string pszFile);
        }

        private static string ReadAndReset(char[] buffer)
        {
            int length = Array.IndexOf(buffer, '\0');
            string value = new string(buffer, 0, length < 0 ? buffer.Length : length);
            buffer[0] = '\0';
            return value;
        }

        internal static ShellLinkInfo Read(string lnkPath, char[] buffer)
        {
            object comObj = null;
            try
            {
                comObj = new ShellLinkComObject();
                IPersistFile persistFile = (IPersistFile)comObj;
                persistFile.Load(lnkPath, 0); // STGM_READ

                IShellLinkW link = (IShellLinkW)comObj;
                buffer[0] = '\0';
                link.GetPath(buffer, buffer.Length, IntPtr.Zero, 0);
                string target = ReadAndReset(buffer);
                link.GetArguments(buffer, buffer.Length);
                string args = ReadAndReset(buffer);
                link.GetWorkingDirectory(buffer, buffer.Length);
                string workDir = ReadAndReset(buffer);
                int iconIndex;
                link.GetIconLocation(buffer, buffer.Length, out iconIndex);
                string iconPath = ReadAndReset(buffer);

                string aumid = null;
                Win32.IPropertyStore propStore = comObj as Win32.IPropertyStore;
                if (propStore != null)
                {
                    Win32.PROPERTYKEY key = Win32.PKEY_AppUserModel_ID;
                    Win32.PROPVARIANT pv;
                    if (propStore.GetValue(ref key, out pv) == 0)
                    {
                        try
                        {
                            if (pv.vt == 31 && pv.p != IntPtr.Zero)
                            {
                                aumid = Marshal.PtrToStringUni(pv.p);
                            }
                        }
                        finally
                        {
                            Win32.PropVariantClear(ref pv);
                        }
                    }
                }

                return new ShellLinkInfo
                {
                    TargetPath = target,
                    Arguments = args,
                    WorkingDirectory = workDir,
                    IconLocation = iconPath,
                    IconIndex = iconIndex,
                    AppUserModelId = aumid
                };
            }
            catch
            {
                return null;
            }
            finally
            {
                if (comObj != null) Marshal.ReleaseComObject(comObj);
            }
        }
    }
}
