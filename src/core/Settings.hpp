#pragma once

#include "core/AiDomain.hpp"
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

struct ChatThreadRecord {
    std::string id;
    std::string title;
    std::string updatedAt;
    std::vector<ChatRecord> messages;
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

    std::vector<ChatThreadRecord> loadThreads(const std::string& domainId);
    bool saveThreads(const std::vector<ChatThreadRecord>& threads, const std::string& domainId);

    std::vector<AiDomainProfile> loadCustomDomains();
    bool saveCustomDomains(const std::vector<AiDomainProfile>& domains);

    std::string kvCheckpointPath(const std::string& domainId, const std::string& threadId) const;
    bool hasKvCheckpoint(const std::string& domainId, const std::string& threadId) const;
    void removeKvCheckpoint(const std::string& domainId, const std::string& threadId) const;

    std::string configDir() const { return configDir_; }

private:
    std::string configDir_;
    std::string settingsPath_;
    std::string historyPath_;
    std::string customDomainsPath_;
};

} // namespace medai
