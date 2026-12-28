#pragma once

namespace keyvoke {

class AutoStartService {
public:
    static bool IsEnabled();
    static void SyncIfMoved();
    static void SetEnabled(bool enabled);
};

} // namespace keyvoke
