#pragma once

#include "ai/GgufInspector.hpp"
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace medai {

struct ChatTurn {
    std::string role;
    std::string content;

    bool operator==(const ChatTurn& o) const {
        return role == o.role && content == o.content;
    }
};

struct InferenceConfig {
    int contextSize = 4096;
    int gpuLayers = 99;
    int threads = 6;
    float temperature = 0.35f;
    int maxTokens = 1024;
};

enum class EngineState {
    Unloaded = 0,
    Loading,
    Ready,
    Generating,
    Error
};

struct EngineTelemetry {
    double evalTps = 0.0;
    double promptTps = 0.0;
    double modelLoadMs = 0.0;
    uint32_t kvTokensUsed = 0;
    uint32_t kvTokensCapacity = 0;
    int32_t gpuLayersOffloaded = 0;
    std::string activeBackend;
};

struct EnginePollUpdate {
    EngineState state = EngineState::Unloaded;
    float loadProgress = 0.0f;
    std::string statusText;
    std::string newTokenChunk;
    bool generationFinished = false;
    bool loadFinished = false;
    bool hasError = false;
    std::string errorMessage;
    EngineTelemetry telemetry;
};

class InferenceEngine {
public:
    InferenceEngine();
    ~InferenceEngine();

    InferenceEngine(const InferenceEngine&) = delete;
    InferenceEngine& operator=(const InferenceEngine&) = delete;

    void loadModelAsync(const std::string& path, const InferenceConfig& cfg);
    void requestCancelLoad();
    void unloadModelAsync();
    void unloadModel(); // synchronous shutdown-safe unload

    void startGenerationAsync(const std::vector<ChatTurn>& history, const InferenceConfig& cfg,
                              const std::string& systemPrompt = "", bool showThinking = false);
    void requestStop();
    void updateThreads(int threads);

    EnginePollUpdate poll();

    EngineState state() const { return state_.load(std::memory_order_acquire); }
    std::string loadedModelPath() const;
    bool isSameModelLoaded(const std::string& path) const;
    GgufMetadata loadedMetadata() const;
    std::string backendName() const;

private:
    struct Impl;
    Impl* impl_ = nullptr;

    std::atomic<EngineState> state_{EngineState::Unloaded};
    std::atomic<bool> cancelLoad_{false};
    std::atomic<bool> cancelGen_{false};
    std::atomic<float> loadProgress_{0.0f};
    std::atomic<uint64_t> jobEpoch_{0};

    mutable std::mutex mutex_;
    std::string loadedPath_;
    GgufMetadata loadedMeta_;
    std::string statusText_ = "No model loaded";
    std::string tokenBuffer_;
    std::string errorMessage_;
    EngineTelemetry telemetry_;
    bool pendingLoadFinished_ = false;
    bool pendingGenFinished_ = false;

    std::mutex workerMutex_;
    std::thread worker_;
    void joinWorker();
};

} // namespace medai
