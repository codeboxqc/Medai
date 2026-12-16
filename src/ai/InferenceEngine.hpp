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

struct HardwareReport {
    std::string cpuName = "CPU";
    std::string cpuIsa = "Standard";
    uint32_t physicalCores = 0;
    uint32_t perfCores = 0;
    uint32_t logicalThreads = 0;
    uint64_t ramTotalBytes = 0;
    uint64_t ramAvailableBytes = 0;
    uint32_t gpuCount = 0;
    std::string primaryGpuName = "None";
    std::string primaryBackend = "CPU";
    uint64_t vramTotalBytes = 0;
    uint64_t vramFreeBytes = 0;
    bool supportsMmap = true;
    bool supportsGpuOffload = false;
};

struct GgufFitPlan {
    bool valid = false;
    bool canLoad = false;
    bool fitsFullGpu = false;
    bool fitsHybrid = false;
    bool fitsCpu = false;
    std::string architecture;
    std::string quantName;
    uint32_t nLayer = 0;
    uint32_t recommendedCtx = 0;
    int32_t recommendedGpuLayers = 0;
    uint64_t fileSizeBytes = 0;
    uint64_t estKvCacheBytes = 0;
    uint64_t estRamRequiredBytes = 0;
    uint64_t estVramRequiredBytes = 0;
    std::string reason;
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

    bool saveKvCheckpoint(const std::string& filepath);
    bool loadKvCheckpoint(const std::string& filepath,
                          const std::vector<ChatTurn>& matchingTurns,
                          const std::string& matchingSystemPrompt);

    HardwareReport queryHardwareReport() const;
    GgufFitPlan inspectModelFit(const std::string& modelPath, int requestedCtx) const;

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
