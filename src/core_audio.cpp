#include "core_audio.h"
#include "common.h"
#include "guids.h"
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <cmath>

namespace keyvoke {

VolumeResult CoreAudioVolume::AdjustPercent(int deltaPercent) {
    EnsureComInitialized();
    VolumeResult result;

    ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(guids::kCLSID_MMDeviceEnumerator, nullptr, CLSCTX_ALL,
                                  guids::kIID_IMMDeviceEnumerator, enumerator.PutVoid());
    if (FAILED(hr) || !enumerator) return result;

    ComPtr<IMMDevice> device;
    hr = enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, device.Put());
    if (FAILED(hr) || !device) return result;

    ComPtr<IAudioEndpointVolume> endpoint;
    hr = device->Activate(guids::kIID_IAudioEndpointVolume, CLSCTX_ALL, nullptr, endpoint.PutVoid());
    if (FAILED(hr) || !endpoint) return result;

    float currentScalar = 0.0f;
    if (FAILED(endpoint->GetMasterVolumeLevelScalar(&currentScalar))) return result;

    BOOL muted = FALSE;
    endpoint->GetMute(&muted);

    int currentPercent = static_cast<int>(std::lround(currentScalar * 100.0));
    int targetPercent = std::clamp(currentPercent + deltaPercent, 0, 100);

    GUID ctx = guids::kGUID_NULL;
    if (deltaPercent > 0 && muted) {
        endpoint->SetMute(FALSE, &ctx);
        muted = FALSE;
    }

    float targetScalar = static_cast<float>(targetPercent) / 100.0f;
    endpoint->SetMasterVolumeLevelScalar(targetScalar, &ctx);

    result.success = true;
    result.percent = targetPercent;
    result.isMuted = (muted != FALSE);
    return result;
}

} // namespace keyvoke
