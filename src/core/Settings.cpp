#include "core/Settings.hpp"
#include "core/JsonLite.hpp"
#include "core/PathUtf8.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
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

std::string sanitizeIdForFilename(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('_');
        }
    }
    return out.empty() ? "default" : out;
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
    settingsPath_      = pathToUtf8(pathFromUtf8(configDir_) / "settings.json");
    historyPath_       = pathToUtf8(pathFromUtf8(configDir_) / "history.json");
    customDomainsPath_ = pathToUtf8(pathFromUtf8(configDir_) / "custom_domains.json");
}

AppSettings SettingsStore::loadSettings() {
    AppSettings s;
    std::string raw;
    if (!readFileText(settingsPath_, raw)) return s;

    json::Value root;
    if (!json::parse(raw, root) || !root.isObject()) return s;

    if (auto* v = root.get("theme"))         s.theme = themeIdFromName(v->asString());
    if (auto* v = root.get("accent_index"))  s.accentIndex = v->asInt(0);
    if (auto* v = root.get("last_model"))    s.lastModel = v->asString();
    if (auto* v = root.get("context_size"))  s.contextSize = v->asInt(4096);
    if (auto* v = root.get("gpu_layers"))    s.gpuLayers = v->asInt(99);
    if (auto* v = root.get("threads"))       s.threads = v->asInt(6);
    if (auto* v = root.get("temperature"))   s.temperature = static_cast<float>(v->asDouble(0.35));
    if (auto* v = root.get("max_tokens"))    s.maxTokens = v->asInt(1024);
    if (auto* v = root.get("show_thinking")) s.showThinking = v->asBool(false);

    if (s.contextSize < 512) s.contextSize = 512;
    if (s.threads < 1) s.threads = 1;
    if (s.maxTokens < 64) s.maxTokens = 64;
    return s;
}

bool SettingsStore::saveSettings(const AppSettings& s) {
    json::Object obj;
    obj["theme"]         = json::Value(std::string(themeName(s.theme)));
    obj["accent_index"]  = json::Value(s.accentIndex);
    obj["last_model"]    = json::Value(s.lastModel);
    obj["context_size"]  = json::Value(s.contextSize);
    obj["gpu_layers"]    = json::Value(s.gpuLayers);
    obj["threads"]       = json::Value(s.threads);
    obj["temperature"]   = json::Value(static_cast<double>(s.temperature));
    obj["max_tokens"]    = json::Value(s.maxTokens);
    obj["show_thinking"] = json::Value(s.showThinking);
    return writeFileText(settingsPath_, json::dump(json::Value(std::move(obj))));
}

std::vector<ChatRecord> SettingsStore::loadHistory(const std::string& domainId) {
    std::string path = domainId.empty()
        ? historyPath_
        : pathToUtf8(pathFromUtf8(configDir_) / pathFromUtf8("history_" + sanitizeIdForFilename(domainId) + ".json"));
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
        : pathToUtf8(pathFromUtf8(configDir_) / pathFromUtf8("history_" + sanitizeIdForFilename(domainId) + ".json"));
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

std::vector<ChatThreadRecord> SettingsStore::loadThreads(const std::string& domainId) {
    std::string safeDom = sanitizeIdForFilename(domainId);
    std::string path = pathToUtf8(pathFromUtf8(configDir_) / pathFromUtf8("threads_" + safeDom + ".json"));
    std::vector<ChatThreadRecord> threads;
    std::string raw;

    if (readFileText(path, raw)) {
        json::Value root;
        if (json::parse(raw, root) && root.isObject()) {
            if (const auto* arr = root.get("threads"); arr && arr->isArray()) {
                for (const auto& tval : arr->asArray()) {
                    if (!tval.isObject()) continue;
                    ChatThreadRecord tr;
                    if (auto* v = tval.get("id"))         tr.id = v->asString();
                    if (auto* v = tval.get("title"))      tr.title = v->asString("Chat");
                    if (auto* v = tval.get("updated_at")) tr.updatedAt = v->asString();
                    if (auto* marr = tval.get("messages"); marr && marr->isArray()) {
                        for (const auto& item : marr->asArray()) {
                            if (!item.isObject()) continue;
                            ChatRecord r;
                            if (auto* v = item.get("role"))       r.role = v->asString();
                            if (auto* v = item.get("text"))       r.text = v->asString();
                            if (auto* v = item.get("model_name")) r.modelName = v->asString();
                            if (auto* v = item.get("timestamp"))  r.timestamp = v->asString();
                            if (!r.role.empty() && !r.text.empty()) {
                                tr.messages.push_back(std::move(r));
                            }
                        }
                    }
                    if (!tr.id.empty()) {
                        threads.push_back(std::move(tr));
                    }
                }
            }
        }
    }

    // Migrate legacy single-thread history_<domainId>.json seamlessly
    if (threads.empty()) {
        auto legacy = loadHistory(domainId);
        ChatThreadRecord initial;
        initial.id = "thread_1";
        initial.title = "Session 1";
        for (const auto& m : legacy) {
            if (m.role == "user" && !m.text.empty()) {
                std::string snippet = m.text.substr(0, std::min<size_t>(28, m.text.size()));
                size_t nl = snippet.find('\n');
                if (nl != std::string::npos) snippet.resize(nl);
                if (!snippet.empty()) initial.title = snippet;
                break;
            }
        }
        initial.messages = std::move(legacy);
        threads.push_back(std::move(initial));
    }
    return threads;
}

bool SettingsStore::saveThreads(const std::vector<ChatThreadRecord>& threads, const std::string& domainId) {
    std::string safeDom = sanitizeIdForFilename(domainId);
    std::string path = pathToUtf8(pathFromUtf8(configDir_) / pathFromUtf8("threads_" + safeDom + ".json"));

    json::Array tarr;
    tarr.reserve(threads.size());
    for (const auto& tr : threads) {
        json::Object tobj;
        tobj["id"]         = json::Value(tr.id);
        tobj["title"]      = json::Value(tr.title);
        tobj["updated_at"] = json::Value(tr.updatedAt);

        json::Array marr;
        marr.reserve(tr.messages.size());
        for (const auto& r : tr.messages) {
            json::Object item;
            item["role"]       = json::Value(r.role);
            item["text"]       = json::Value(r.text);
            item["model_name"] = json::Value(r.modelName);
            item["timestamp"]  = json::Value(r.timestamp);
            marr.emplace_back(std::move(item));
        }
        tobj["messages"] = json::Value(std::move(marr));
        tarr.emplace_back(std::move(tobj));
    }

    json::Object root;
    root["threads"] = json::Value(std::move(tarr));
    return writeFileText(path, json::dump(json::Value(std::move(root))));
}

std::vector<AiDomainProfile> SettingsStore::loadCustomDomains() {
    std::vector<AiDomainProfile> out;
    std::string raw;
    if (!readFileText(customDomainsPath_, raw)) return out;

    json::Value root;
    if (!json::parse(raw, root) || !root.isObject()) return out;
    const auto* arr = root.get("domains");
    if (!arr || !arr->isArray()) return out;

    for (const auto& item : arr->asArray()) {
        if (!item.isObject()) continue;
        AiDomainProfile d;
        d.isCustom = true;
        if (auto* v = item.get("id"))             d.id = v->asString();
        if (auto* v = item.get("title"))          d.title = v->asString();
        if (auto* v = item.get("badge"))          d.badge = v->asString("CUSTOM AI");
        if (auto* v = item.get("description"))    d.description = v->asString();
        if (auto* v = item.get("model_filename")) d.modelFilename = v->asString();
        if (auto* v = item.get("download_url"))   d.downloadUrl = v->asString();
        if (auto* v = item.get("system_prompt"))  d.systemPrompt = v->asString();
        if (auto* v = item.get("icon"))           d.icon = domainIconFromInt(v->asInt(5));

        int r = 56, g = 189, b = 248;
        if (auto* v = item.get("accent_r")) r = std::clamp(v->asInt(56), 0, 255);
        if (auto* v = item.get("accent_g")) g = std::clamp(v->asInt(189), 0, 255);
        if (auto* v = item.get("accent_b")) b = std::clamp(v->asInt(248), 0, 255);
        d.accent = SDL_Color{static_cast<Uint8>(r), static_cast<Uint8>(g), static_cast<Uint8>(b), 255};

        if (!d.id.empty() && !d.title.empty() && !d.modelFilename.empty()) {
            out.push_back(std::move(d));
        }
    }
    return out;
}

bool SettingsStore::saveCustomDomains(const std::vector<AiDomainProfile>& domains) {
    json::Array arr;
    for (const auto& d : domains) {
        if (!d.isCustom) continue;
        json::Object obj;
        obj["id"]             = json::Value(d.id);
        obj["title"]          = json::Value(d.title);
        obj["badge"]          = json::Value(d.badge);
        obj["description"]    = json::Value(d.description);
        obj["model_filename"] = json::Value(d.modelFilename);
        obj["download_url"]   = json::Value(d.downloadUrl);
        obj["system_prompt"]  = json::Value(d.systemPrompt);
        obj["icon"]           = json::Value(static_cast<int>(d.icon));
        obj["accent_r"]       = json::Value(static_cast<int>(d.accent.r));
        obj["accent_g"]       = json::Value(static_cast<int>(d.accent.g));
        obj["accent_b"]       = json::Value(static_cast<int>(d.accent.b));
        arr.emplace_back(std::move(obj));
    }
    json::Object root;
    root["domains"] = json::Value(std::move(arr));
    return writeFileText(customDomainsPath_, json::dump(json::Value(std::move(root))));
}

std::string SettingsStore::kvCheckpointPath(const std::string& domainId, const std::string& threadId) const {
    std::string fname = "kv_" + sanitizeIdForFilename(domainId) + "_" + sanitizeIdForFilename(threadId) + ".bin";
    return pathToUtf8(pathFromUtf8(configDir_) / pathFromUtf8(fname));
}

bool SettingsStore::hasKvCheckpoint(const std::string& domainId, const std::string& threadId) const {
    std::error_code ec;
    return fs::exists(pathFromUtf8(kvCheckpointPath(domainId, threadId)), ec);
}

void SettingsStore::removeKvCheckpoint(const std::string& domainId, const std::string& threadId) const {
    std::error_code ec;
    fs::remove(pathFromUtf8(kvCheckpointPath(domainId, threadId)), ec);
}

} // namespace medai
