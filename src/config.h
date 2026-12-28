#pragma once

#include "models.h"
#include <optional>
#include <string>
#include <vector>

namespace keyvoke {

struct YamlImportSummary {
    int builtInUpdated = 0;
    int customMatched = 0;
    std::vector<std::wstring> unmatchedApps;
    std::vector<std::wstring> importedFiles;
    std::optional<bool> startWithWindows;
};

class ConfigService {
public:
    static std::wstring ConfigFilePath();
    static AppConfig Load();
    static bool Save(AppConfig& config, std::wstring* errorMessage = nullptr);

    static std::wstring ExportToYamlString(AppConfig& config, bool startWithWindows);
    static bool ExportToYamlFile(AppConfig& config, bool startWithWindows, const std::wstring& filePath, std::wstring* errorMessage = nullptr);

    static bool ImportFromYamlFile(const std::wstring& filePath,
                                   AppConfig& targetConfig,
                                   const std::vector<DiscoverableApp>& discoveredApps,
                                   YamlImportSummary& outSummary,
                                   std::wstring* errorMessage = nullptr);
};

} // namespace keyvoke
