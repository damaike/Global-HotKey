#pragma once

#include "models.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace keyvoke {

struct IconBitmap {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> bgra; // Premultiplied 32-bit BGRA top-down

    bool IsValid() const { return width > 0 && height > 0 && bgra.size() == static_cast<size_t>(width) * height * 4; }
};

class AppDiscoveryService {
public:
    static std::vector<DiscoverableApp> DiscoverAll(bool prepareSearch = true);
    static void DiscoverAsync(std::function<void(std::vector<DiscoverableApp>)> onCompleted, bool prepareSearch = true);
    static std::wstring ExtractChromiumAppId(std::wstring_view args);

    static IconBitmap ExtractIconBitmap(const std::wstring& primaryPath,
                                        int iconIndex,
                                        const std::wstring& fallbackPath,
                                        bool isDarkTheme,
                                        int targetSize = 32);

    static IconBitmap ExtractShellItemIcon(const std::wstring& parsingName,
                                           bool isDarkTheme,
                                           int targetSize = 32);
};

} // namespace keyvoke
