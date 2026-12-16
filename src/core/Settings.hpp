#pragma once

#include "core/Theme.hpp"
#include <string>
#include <vector>

namespace medai {

struct ChatRecord {
    std::string role;   // "user" or "assistant"
    std::string text;
    std::string modelName;
    std::string timestamp;
};

struct AppSettings {
    ThemeId theme = ThemeId::Graphite;
    int accentIndex = 0;
    std::string lastModel;
    int contextSize = 4096;
    int gpuLayers = 99;
    int threads = 6;
    float temperature = 0.35f;
    int maxTokens = 1024;
    bool showThinking = false;
};

class SettingsStore {
public:
    void init(const std::string& baseDir);

    AppSettings loadSettings();
    bool saveSettings(const AppSettings& s);

    std::vector<ChatRecord> loadHistory(const std::string& domainId = "");
    bool saveHistory(const std::vector<ChatRecord>& records, const std::string& domainId = "");

    std::string configDir() const { return configDir_; }

private:
    std::string configDir_;
    std::string settingsPath_;
    std::string historyPath_;
};

} // namespace medai
