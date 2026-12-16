#include "core/Settings.hpp"
#include "core/JsonLite.hpp"
#include "core/PathUtf8.hpp"
#include <SDL3/SDL.h>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace medai {

namespace {

bool readFileText(const std::string& path, std::string& out) {
    std::ifstream in(pathFromUtf8(path), std::ios::binary);
    if (!in.is_open()) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

bool writeFileText(const std::string& path, const std::string& text) {
    std::error_code ec;
    fs::path p = pathFromUtf8(path);
    fs::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    return out.good();
}

bool isDirWritable(const fs::path& dir) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    fs::path probe = dir / ".medai_write_probe";
    std::ofstream f(probe);
    if (!f.is_open()) return false;
    f.close();
    fs::remove(probe, ec);
    return true;
}

} // namespace

void SettingsStore::init(const std::string& baseDir) {
    fs::path candidate = pathFromUtf8(baseDir) / "config";
    if (isDirWritable(candidate)) {
        configDir_ = pathToUtf8(candidate);
    } else {
        char* pref = SDL_GetPrefPath("MedAI", "MedAI");
        if (pref) {
            configDir_ = pathToUtf8(pathFromUtf8(pref) / "config");
            SDL_free(pref);
        } else {
            configDir_ = "./config";
        }
    }
    settingsPath_ = pathToUtf8(pathFromUtf8(configDir_) / "settings.json");
    historyPath_  = pathToUtf8(pathFromUtf8(configDir_) / "history.json");
}

AppSettings SettingsStore::loadSettings() {
    AppSettings s;
    std::string raw;
    if (!readFileText(settingsPath_, raw)) return s;

    json::Value root;
    if (!json::parse(raw, root) || !root.isObject()) return s;

    if (auto* v = root.get("theme"))        s.theme = themeIdFromName(v->asString());
    if (auto* v = root.get("accent_index")) s.accentIndex = v->asInt(0);
    if (auto* v = root.get("last_model"))   s.lastModel = v->asString();
    if (auto* v = root.get("context_size")) s.contextSize = v->asInt(4096);
    if (auto* v = root.get("gpu_layers"))   s.gpuLayers = v->asInt(99);
    if (auto* v = root.get("threads"))      s.threads = v->asInt(6);
    if (auto* v = root.get("temperature"))  s.temperature = static_cast<float>(v->asDouble(0.35));
    if (auto* v = root.get("max_tokens"))   s.maxTokens = v->asInt(1024);
    if (auto* v = root.get("show_thinking"))s.showThinking = v->asBool(false);

    if (s.contextSize < 512) s.contextSize = 512;
    if (s.threads < 1) s.threads = 1;
    if (s.maxTokens < 64) s.maxTokens = 64;
    return s;
}

bool SettingsStore::saveSettings(const AppSettings& s) {
    json::Object obj;
    obj["theme"]        = json::Value(std::string(themeName(s.theme)));
    obj["accent_index"] = json::Value(s.accentIndex);
    obj["last_model"]   = json::Value(s.lastModel);
    obj["context_size"] = json::Value(s.contextSize);
    obj["gpu_layers"]   = json::Value(s.gpuLayers);
    obj["threads"]      = json::Value(s.threads);
    obj["temperature"]  = json::Value(static_cast<double>(s.temperature));
    obj["max_tokens"]   = json::Value(s.maxTokens);
    obj["show_thinking"]= json::Value(s.showThinking);
    return writeFileText(settingsPath_, json::dump(json::Value(std::move(obj))));
}

std::vector<ChatRecord> SettingsStore::loadHistory(const std::string& domainId) {
    std::string path = domainId.empty()
        ? historyPath_
        : pathToUtf8(pathFromUtf8(configDir_) / pathFromUtf8("history_" + domainId + ".json"));
    std::vector<ChatRecord> records;
    std::string raw;
    if (!readFileText(path, raw)) return records;

    json::Value root;
    if (!json::parse(raw, root) || !root.isObject()) return records;
    const auto* arr = root.get("messages");
    if (!arr || !arr->isArray()) return records;

    for (const auto& item : arr->asArray()) {
        if (!item.isObject()) continue;
        ChatRecord r;
        if (auto* v = item.get("role"))       r.role = v->asString();
        if (auto* v = item.get("text"))       r.text = v->asString();
        if (auto* v = item.get("model_name")) r.modelName = v->asString();
        if (auto* v = item.get("timestamp"))  r.timestamp = v->asString();
        if (!r.role.empty() && !r.text.empty()) {
            records.push_back(std::move(r));
        }
    }
    return records;
}

bool SettingsStore::saveHistory(const std::vector<ChatRecord>& records, const std::string& domainId) {
    std::string path = domainId.empty()
        ? historyPath_
        : pathToUtf8(pathFromUtf8(configDir_) / pathFromUtf8("history_" + domainId + ".json"));
    json::Array arr;
    arr.reserve(records.size());
    for (const auto& r : records) {
        json::Object item;
        item["role"]       = json::Value(r.role);
        item["text"]       = json::Value(r.text);
        item["model_name"] = json::Value(r.modelName);
        item["timestamp"]  = json::Value(r.timestamp);
        arr.emplace_back(std::move(item));
    }
    json::Object root;
    root["messages"] = json::Value(std::move(arr));
    return writeFileText(path, json::dump(json::Value(std::move(root))));
}

} // namespace medai
