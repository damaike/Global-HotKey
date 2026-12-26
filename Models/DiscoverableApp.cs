using System.Collections.Generic;
using System.Windows.Media;

namespace GlobalHotkey.Models
{
    public class DiscoverableApp
    {
        public string Name { get; set; }
        public string Kind { get; set; }
        public string Target { get; set; }
        public string Arguments { get; set; }
        public string WorkingDirectory { get; set; }
        public string AppUserModelId { get; set; }
        public string ExecutablePath { get; set; }
        public string IconPath { get; set; }
        public int IconIndex { get; set; }
        public ImageSource Icon { get; set; }
        public List<string> SearchTokens { get; set; }

        public string KindLabel
        {
            get { return TargetKinds.GetDisplayLabel(Kind); }
        }

        public string Subtitle
        {
            get
            {
                if (!string.IsNullOrEmpty(ExecutablePath))
                {
                    return System.IO.Path.GetFileName(ExecutablePath);
                }
                if (!string.IsNullOrEmpty(Target))
                {
                    return Target;
                }
                return KindLabel;
            }
        }
    }
}
