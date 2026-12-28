#pragma once

namespace keyvoke {

struct VolumeResult {
    bool success = false;
    int percent = 0;
    bool isMuted = false;
};

class CoreAudioVolume {
public:
    static VolumeResult AdjustPercent(int deltaPercent);
};

} // namespace keyvoke
