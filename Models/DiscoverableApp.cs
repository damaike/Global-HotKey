using System.Collections.Generic;

namespace KeyVoke.Models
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
        public List<string> SearchTokens { get; set; }

        public string KindLabel
        {
            get { return TargetKinds.GetDisplayLabel(Kind); }
        }

        private string _subtitlePath;
        private string _fileName;

        public string Subtitle
        {
            get
            {
                if (!string.IsNullOrEmpty(ExecutablePath))
                {
                    if (_subtitlePath != ExecutablePath)
                    {
                        _fileName = System.IO.Path.GetFileName(ExecutablePath);
                        _subtitlePath = ExecutablePath;
                    }
                    return _fileName;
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
