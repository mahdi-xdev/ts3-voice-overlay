#pragma once

#include "settings/Settings.h"

#include <filesystem>
#include <mutex>
#include <string>

namespace ts3vo {

struct SettingsLoadResult {
    Settings              settings;
    bool                  loadedFromFile   = false;
    bool                  recoveredCorrupt = false;
    std::filesystem::path backupPath;
    std::string           errorMessage;
};

class SettingsStore {
public:
    explicit SettingsStore(std::filesystem::path dataDirectory);

    SettingsLoadResult Load();
    bool Save(const Settings& settings, std::string* outError = nullptr);

    Settings GetCurrent() const;
    void SetCurrent(const Settings& settings);

    std::filesystem::path GetSettingsFilePath() const { return filePath_; }
    std::filesystem::path GetDataDirectory() const { return dataDirectory_; }

private:
    bool WriteFileAtomically(const std::string& content, std::string* outError) const;

    mutable std::mutex    mutex_;
    std::filesystem::path dataDirectory_;
    std::filesystem::path filePath_;
    Settings              current_ = Settings::Defaults();
};

} // namespace ts3vo
