#pragma once

#include "models.h"

namespace keyvoke {

class AppLauncher {
public:
    static void LaunchOrActivate(const CustomHotkeyEntry& entry);
};

} // namespace keyvoke
