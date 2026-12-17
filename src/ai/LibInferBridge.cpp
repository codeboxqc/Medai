#include "ai/InferenceEngine.hpp"
#include "core/PathUtf8.hpp"
#include "core/SystemMonitor.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>

// ============================================================================
// In-Memory AI Inference Bridge (ZERO CLI / ZERO Subprocess Spawning)
//
// 1) Primary target: github.com/codeboxqc/libinfer (-DMEDAI_LIBINFER_DIR=...)
//    Uses hardware-aware profile auto-tuning, mmap zero-copy weights,
//    Flash Attention, N-gram prompt-lookup speculation, and KV-cache prefix
//    reuse across multi-turn conversations.
// 2) Secondary direct in-memory backend: llama.cpp C API (-DMEDAI_LLAMACPP_DIR=...)
// ============================================================================

#if defined(MEDAI_HAS_LIBINFER)
    #include "infer.h"
#elif defined(MEDAI_HAS_LLAMACPP)
    #include "llama.h"
#endif

namespace medai {

namespace {

const char* kMedicalSystemPrompt =
    "You are MedAI, a friendly, conversational local medical education assistant. "
    "Respond directly and naturally to the user's message. If the user greets you (e.g. 'hello', 'hi', 'allo'), "
    "greet them back briefly and ask what medical topic or question they would like help with. "
    "When answering medical questions, explain pathophysiology, symptoms, and terminology clearly in structured paragraphs. "
    "Always distinguish general educational information from a clinical diagnosis.";

bool pathsReferToSameFile(const std::string& a, const std::string& b) {
    if (a.empty() || b.empty()) return false;
    if (a == b) return true;
    std::error_code ec1, ec2;
    auto ca = std::filesystem::weakly_canonical(pathFromUtf8(a), ec1);
    auto cb = std::filesystem::weakly_canonical(pathFromUtf8(b), ec2);
    if (!ec1 && !ec2) return ca == cb;
    return false;
}

} // namespace

struct InferenceEngine::Impl {
    std::mutex ctxMutex;

#if defined(MEDAI_HAS_LIBINFER)
    std::atomic<infer_ctx*> activeCtx{nullptr};
    infer_ctx* ctx = nullptr;
    std::string cachedSystemPrompt;
    std::vector<ChatTurn> cachedTurns;
#elif defined(MEDAI_HAS_LLAMACPP)
    llama_model* model = nullptr;
    llama_context* ctx = nullptr;
    bool backendInit = false;
#else
    int unused = 0;
#endif

    void resetKvHistoryLocked() {
#if defined(MEDAI_HAS_LIBINFER)
        cachedSystemPrompt.clear();
        cachedTurns.clear();
#endif
    }

    void abortActive() {
#if defined(MEDAI_HAS_LIBINFER)
        if (infer_ctx* c = activeCtx.load(std::memory_order_acquire)) {
            infer_abort(c);
        }
#endif
    }

    void unloadLocked() {
        resetKvHistoryLocked();
#if defined(MEDAI_HAS_LIBINFER)
        if (ctx) {
            infer_abort(ctx);
            (void)infer_unload_model(ctx);
        }
#elif defined(MEDAI_HAS_LLAMACPP)
        if (ctx) {
            llama_free(ctx);
            ctx = nullptr;
        }
        if (model) {
            llama_model_free(model);
            model = nullptr;
        }
#endif
    }

    void destroyLocked() {
        unloadLocked();
#if defined(MEDAI_HAS_LIBINFER)
        if (ctx) {
            activeCtx.store(nullptr, std::memory_order_release);
            infer_free(ctx);
            ctx = nullptr;
        }
#endif
    }
};

InferenceEngine::InferenceEngine() : impl_(new Impl()) {
#if defined(MEDAI_HAS_LLAMACPP)
    ggml_backend_load_all();
    llama_backend_init();
    impl_->backendInit = true;
#endif
}

InferenceEngine::~InferenceEngine() {
    unloadModel();
    {
        std::lock_guard<std::mutex> lock(impl_->ctxMutex);
        impl_->destroyLocked();
    }
#if defined(MEDAI_HAS_LLAMACPP)
    if (impl_->backendInit) {
        llama_backend_free();
    }
#endif
    delete impl_;
}

void InferenceEngine::joinWorker() {
    std::thread toJoin;
    {
        std::lock_guard<std::mutex> wlock(workerMutex_);
        if (worker_.joinable()) {
            toJoin = std::move(worker_);
        }
    }
    if (toJoin.joinable()) {
        toJoin.join();
    }
}

std::string InferenceEngine::backendName() const {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!telemetry_.activeBackend.empty()) {
#if defined(MEDAI_HAS_LIBINFER)
            return "libinfer (" + telemetry_.activeBackend + ")";
#endif
        }
    }
#if defined(MEDAI_HAS_LIBINFER)
    return "codeboxqc/libinfer (in-memory)";
#elif defined(MEDAI_HAS_LLAMACPP)
    return "llama.cpp C API (in-memory)";
#else
    return "Standalone Preview";
#endif
}

std::string InferenceEngine::loadedModelPath() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return loadedPath_;
}

bool InferenceEngine::isSameModelLoaded(const std::string& path) const {
    if (state_.load(std::memory_order_acquire) != EngineState::Ready) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    return pathsReferToSameFile(loadedPath_, path);
}

GgufMetadata InferenceEngine::loadedMetadata() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return loadedMeta_;
}

void InferenceEngine::requestCancelLoad() {
    jobEpoch_.fetch_add(1, std::memory_order_acq_rel);
    cancelLoad_.store(true, std::memory_order_release);
    cancelGen_.store(true, std::memory_order_release);
    impl_->abortActive();
    if (state_.load(std::memory_order_acquire) == EngineState::Loading) {
        std::lock_guard<std::mutex> lock(mutex_);
        loadedPath_.clear();
        loadedMeta_ = GgufMetadata{};
        statusText_ = "Model load cancelled";
        state_.store(EngineState::Unloaded, std::memory_order_release);
    }
}

void InferenceEngine::unloadModelAsync() {
    const uint64_t epoch = jobEpoch_.fetch_add(1, std::memory_order_acq_rel) + 1;
    cancelLoad_.store(true, std::memory_order_release);
    cancelGen_.store(true, std::memory_order_release);
    impl_->abortActive();

    {
        std::lock_guard<std::mutex> lock(mutex_);
        loadedPath_.clear();
        loadedMeta_ = GgufMetadata{};
        telemetry_ = EngineTelemetry{};
        loadProgress_.store(0.0f, std::memory_order_release);
        statusText_ = "Model unloaded";
        errorMessage_.clear();
        state_.store(EngineState::Unloaded, std::memory_order_release);
    }

    std::lock_guard<std::mutex> wlock(workerMutex_);
    std::thread prev = std::move(worker_);
    worker_ = std::thread([this, epoch, prev = std::move(prev)]() mutable {
        if (prev.joinable()) prev.join();
        if (jobEpoch_.load(std::memory_order_acquire) != epoch) return;
        std::lock_guard<std::mutex> clock(impl_->ctxMutex);
        impl_->unloadLocked();
    });
}

void InferenceEngine::unloadModel() {
    jobEpoch_.fetch_add(1, std::memory_order_acq_rel);
    cancelLoad_.store(true, std::memory_order_release);
    cancelGen_.store(true, std::memory_order_release);
    impl_->abortActive();
    joinWorker();

    {
        std::lock_guard<std::mutex> clock(impl_->ctxMutex);
        impl_->unloadLocked();
    }

    std::lock_guard<std::mutex> lock(mutex_);
    loadedPath_.clear();
    loadedMeta_ = GgufMetadata{};
    telemetry_ = EngineTelemetry{};
    loadProgress_.store(0.0f, std::memory_order_release);
    statusText_ = "Model unloaded";
    errorMessage_.clear();
    state_.store(EngineState::Unloaded, std::memory_order_release);
}

void InferenceEngine::updateThreads(int threads) {
    if (threads < 1) return;
#if defined(MEDAI_HAS_LIBINFER)
    if (state_.load(std::memory_order_acquire) == EngineState::Ready) {
        if (std::unique_lock<std::mutex> clock(impl_->ctxMutex, std::try_to_lock); clock.owns_lock()) {
            if (impl_->ctx) {
                (void)infer_set_threads(impl_->ctx, threads, 0);
            }
        }
    }
#endif
}

bool InferenceEngine::saveKvCheckpoint(const std::string& filepath) {
    if (filepath.empty() || state_.load(std::memory_order_acquire) != EngineState::Ready) {
        return false;
    }
#if defined(MEDAI_HAS_LIBINFER)
    std::unique_lock<std::mutex> clock(impl_->ctxMutex, std::try_to_lock);
    if (!clock.owns_lock() || !impl_->ctx) return false;
    std::error_code ec;
    std::filesystem::create_directories(pathFromUtf8(filepath).parent_path(), ec);
    return infer_state_save(impl_->ctx, filepath.c_str());
#else
    return false;
#endif
}

bool InferenceEngine::loadKvCheckpoint(const std::string& filepath,
                                       const std::vector<ChatTurn>& matchingTurns,
                                       const std::string& matchingSystemPrompt) {
    if (filepath.empty() || state_.load(std::memory_order_acquire) != EngineState::Ready) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(pathFromUtf8(filepath), ec)) {
        return false;
    }
#if defined(MEDAI_HAS_LIBINFER)
    std::unique_lock<std::mutex> clock(impl_->ctxMutex, std::try_to_lock);
    if (!clock.owns_lock() || !impl_->ctx) return false;
    if (!infer_state_load(impl_->ctx, filepath.c_str())) {
        impl_->resetKvHistoryLocked();
        return false;
    }
    impl_->cachedTurns = matchingTurns;
    impl_->cachedSystemPrompt = matchingSystemPrompt.empty() ? kMedicalSystemPrompt : matchingSystemPrompt;

    infer_perf_metrics pm{};
    pm.struct_size = static_cast<uint32_t>(sizeof(pm));
    if (infer_get_perf_metrics(impl_->ctx, &pm)) {
        std::lock_guard<std::mutex> lock(mutex_);
        telemetry_.kvTokensUsed = pm.kv_tokens_used;
        telemetry_.kvTokensCapacity = pm.kv_tokens_capacity;
    }
    return true;
#else
    (void)matchingTurns;
    (void)matchingSystemPrompt;
    return false;
#endif
}

HardwareReport InferenceEngine::queryHardwareReport() const {
    HardwareReport rep;
    auto mem = querySystemMemory();
    rep.ramTotalBytes = mem.systemTotalBytes;
    rep.logicalThreads = std::max(1u, std::thread::hardware_concurrency());
    rep.physicalCores = rep.logicalThreads;
    rep.perfCores = rep.logicalThreads;

#if defined(MEDAI_HAS_LIBINFER)
    infer_hw_info hw{};
    hw.struct_size = static_cast<uint32_t>(sizeof(hw));
    if (infer_get_hardware_info(&hw)) {
        if (hw.cpu_name[0]) rep.cpuName = hw.cpu_name;
        if (hw.cpu_isa_str[0]) rep.cpuIsa = hw.cpu_isa_str;
        rep.physicalCores = hw.physical_cores;
        rep.perfCores = hw.perf_cores;
        rep.logicalThreads = hw.logical_threads;
        if (hw.ram_total_bytes > 0) rep.ramTotalBytes = hw.ram_total_bytes;
        rep.ramAvailableBytes = hw.ram_available_bytes;
        rep.gpuCount = hw.gpu_count;
        if (hw.primary_gpu_name[0]) rep.primaryGpuName = hw.primary_gpu_name;
        if (hw.primary_backend[0]) rep.primaryBackend = hw.primary_backend;
        rep.vramTotalBytes = hw.vram_total_bytes;
        rep.vramFreeBytes = hw.vram_free_bytes;
        rep.supportsMmap = hw.supports_mmap;
        rep.supportsGpuOffload = hw.supports_gpu_offload;
    }
#endif
    return rep;
}

GgufFitPlan InferenceEngine::inspectModelFit(const std::string& modelPath, int requestedCtx) const {
    GgufFitPlan out;
    if (modelPath.empty()) return out;

#if defined(MEDAI_HAS_LIBINFER)
    infer_model_params mp{};
    infer_model_default_params_v2(&mp, static_cast<uint32_t>(sizeof(mp)));
    mp.requested_ctx = static_cast<uint32_t>(std::max(512, requestedCtx));
    mp.allow_ctx_reduction = true;

    infer_gguf_plan plan{};
    plan.struct_size = static_cast<uint32_t>(sizeof(plan));
    if (infer_inspect_gguf(modelPath.c_str(), &mp, &plan)) {
        out.valid = true;
        out.canLoad = plan.can_load;
        out.fitsFullGpu = plan.fits_full_gpu;
        out.fitsHybrid = plan.fits_hybrid;
        out.fitsCpu = plan.fits_cpu;
        out.architecture = plan.architecture;
        out.quantName = plan.quant_name;
        out.nLayer = plan.n_layer;
        out.recommendedCtx = plan.recommended_ctx;
        out.recommendedGpuLayers = plan.recommended_gpu_layers;
        out.fileSizeBytes = plan.file_size_bytes;
        out.estKvCacheBytes = plan.est_kv_cache_bytes;
        out.estRamRequiredBytes = plan.est_ram_required_bytes;
        out.estVramRequiredBytes = plan.est_vram_required_bytes;
        if (plan.reason[0]) out.reason = plan.reason;
        return out;
    }
#endif

    GgufMetadata meta = inspectGgufFile(modelPath);
    if (meta.valid) {
        out.valid = true;
        out.architecture = meta.architecture;
        out.quantName = meta.quantizationLabel;
        out.fileSizeBytes = meta.fileSizeBytes;
        out.recommendedCtx = static_cast<uint32_t>(std::max(512, requestedCtx));
        out.estRamRequiredBytes = meta.fileSizeBytes + 512ULL * 1024ULL * 1024ULL;
        auto mem = querySystemMemory();
        out.fitsCpu = (mem.systemTotalBytes == 0) || (out.estRamRequiredBytes < mem.systemTotalBytes);
        out.canLoad = out.fitsCpu;
        out.reason = out.canLoad ? "Estimated to fit in system RAM" : "Model size exceeds total system RAM";
    }
    return out;
}

void InferenceEngine::loadModelAsync(const std::string& path, const InferenceConfig& cfg) {
    const uint64_t epoch = jobEpoch_.fetch_add(1, std::memory_order_acq_rel) + 1;
    cancelLoad_.store(true, std::memory_order_release);
    cancelGen_.store(true, std::memory_order_release);
    impl_->abortActive();

    loadProgress_.store(0.05f, std::memory_order_release);
    state_.store(EngineState::Loading, std::memory_order_release);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        loadedPath_.clear();
        loadedMeta_ = inspectGgufFile(path);
        telemetry_ = EngineTelemetry{};
        statusText_ = "Mapping GGUF weights into memory...";
        errorMessage_.clear();
        pendingLoadFinished_ = false;
    }

    // Move previous worker into the new background worker so the UI thread NEVER freezes!
    std::lock_guard<std::mutex> wlock(workerMutex_);
    std::thread prev = std::move(worker_);
    worker_ = std::thread([this, path, cfg, epoch, prev = std::move(prev)]() mutable {
        if (prev.joinable()) {
            prev.join();
        }
        // Check if this load request was superseded or cancelled while waiting for prev
        if (jobEpoch_.load(std::memory_order_acquire) != epoch) {
            return;
        }
        cancelLoad_.store(false, std::memory_order_release);
        cancelGen_.store(false, std::memory_order_release);

        std::lock_guard<std::mutex> clock(impl_->ctxMutex);
        impl_->unloadLocked();

        if (jobEpoch_.load(std::memory_order_acquire) != epoch || cancelLoad_.load(std::memory_order_acquire)) {
            return;
        }

        GgufMetadata meta = inspectGgufFile(path);
        if (!meta.valid) {
            if (jobEpoch_.load(std::memory_order_acquire) == epoch) {
                std::lock_guard<std::mutex> lock(mutex_);
                errorMessage_ = "Invalid or unreadable GGUF file: " + path;
                statusText_ = "Model load failed";
                pendingLoadFinished_ = true;
                state_.store(EngineState::Error, std::memory_order_release);
            }
            return;
        }

        loadProgress_.store(0.20f, std::memory_order_release);

#if defined(MEDAI_HAS_LIBINFER)
        if (!impl_->ctx) {
            char errBuf[512] = {};
            impl_->ctx = infer_init_ex(errBuf, sizeof(errBuf));
            if (!impl_->ctx) {
                if (jobEpoch_.load(std::memory_order_acquire) == epoch) {
                    std::lock_guard<std::mutex> lock(mutex_);
                    errorMessage_ = std::string("infer_init_ex failed: ") + errBuf;
                    statusText_ = "libinfer init failed";
                    pendingLoadFinished_ = true;
                    state_.store(EngineState::Error, std::memory_order_release);
                }
                return;
            }
            impl_->activeCtx.store(impl_->ctx, std::memory_order_release);
        }

        // Hardware-aware fast loading parameters (mmap + Flash Attention + prompt-lookup + safe GPU/CPU auto-fallback)
        infer_model_params mparams{};
        mparams.struct_size = static_cast<uint32_t>(sizeof(mparams));
        if (!infer_recommend_model_params_ex(path.c_str(), INFER_PROFILE_MAX_SPEED, &mparams)) {
            infer_model_default_params_v2(&mparams, static_cast<uint32_t>(sizeof(mparams)));
        }
        mparams.requested_ctx = static_cast<uint32_t>(std::max(512, cfg.contextSize));
        mparams.allow_ctx_reduction = true;
        mparams.use_mmap = true;
        mparams.use_mlock = false;
        mparams.flash_attn = true;
        mparams.flash_attn_mode = INFER_FLASH_ATTN_AUTO;
        mparams.strict_gpu = false;
        mparams.allow_gpu_layer_reduction = true;
        mparams.enable_perf = true;
        mparams.prompt_lookup = true;

        // Prefer GPU offload first whenever hardware supports it; libinfer will auto-reduce layers or fall back to CPU if VRAM is insufficient
        infer_hw_info hw{};
        hw.struct_size = static_cast<uint32_t>(sizeof(hw));
        if (infer_get_hardware_info(&hw) && !hw.supports_gpu_offload) {
            mparams.n_gpu_layers = 0;
            mparams.backend_pref = INFER_BACKEND_CPU;
        } else {
            mparams.backend_pref = INFER_BACKEND_AUTO;
            mparams.n_gpu_layers = (cfg.gpuLayers > 0) ? cfg.gpuLayers : 99;
        }

        if (cfg.threads > 0) {
            mparams.n_threads = cfg.threads;
            mparams.n_threads_batch = 0; // auto-use all physical cores for fast prompt prefill
        }

        loadProgress_.store(0.35f, std::memory_order_release);
        bool ok = infer_load_model_ex(impl_->ctx, path.c_str(), &mparams);
        if (!ok && !cancelLoad_.load(std::memory_order_acquire) && mparams.n_gpu_layers != 0) {
            mparams.n_gpu_layers = 0;
            mparams.backend_pref = INFER_BACKEND_CPU;
            ok = infer_load_model_ex(impl_->ctx, path.c_str(), &mparams);
        }

        if (jobEpoch_.load(std::memory_order_acquire) != epoch || cancelLoad_.load(std::memory_order_acquire)) {
            impl_->unloadLocked();
            return;
        }

        if (!ok) {
            char errBuf[512] = {};
            infer_get_last_error(impl_->ctx, errBuf, sizeof(errBuf));
            std::lock_guard<std::mutex> lock(mutex_);
            errorMessage_ = errBuf[0] ? std::string(errBuf) : "infer_load_model_ex() failed.";
            std::fprintf(stderr, "MedAI load error: %s\n", errorMessage_.c_str());
            statusText_ = "Load failed";
            pendingLoadFinished_ = true;
            state_.store(EngineState::Error, std::memory_order_release);
            return;
        }

        EngineTelemetry telem;
        infer_perf_metrics pm{};
        pm.struct_size = static_cast<uint32_t>(sizeof(pm));
        if (infer_get_perf_metrics(impl_->ctx, &pm)) {
            telem.modelLoadMs = pm.model_load_ms;
            telem.kvTokensUsed = pm.kv_tokens_used;
            telem.kvTokensCapacity = pm.kv_tokens_capacity;
            telem.gpuLayersOffloaded = pm.gpu_layers_offloaded;
            if (pm.backend_name[0]) telem.activeBackend = pm.backend_name;
        }
        loadProgress_.store(1.0f, std::memory_order_release);

#elif defined(MEDAI_HAS_LLAMACPP)
        EngineTelemetry telem;
        telem.activeBackend = "llama.cpp";
        struct ProgressCtx {
            std::atomic<float>* progress;
            std::atomic<bool>* cancel;
            std::atomic<uint64_t>* epochPtr;
            uint64_t expectedEpoch;
        } pctx{&loadProgress_, &cancelLoad_, &jobEpoch_, epoch};

        llama_model_params mparams = llama_model_default_params();
        mparams.n_gpu_layers = cfg.gpuLayers;
        mparams.use_mmap = true;
        mparams.progress_callback_user_data = &pctx;
        mparams.progress_callback = [](float progress, void* userData) -> bool {
            auto* c = static_cast<ProgressCtx*>(userData);
            c->progress->store(progress, std::memory_order_release);
            return !c->cancel->load(std::memory_order_acquire) &&
                   c->epochPtr->load(std::memory_order_acquire) == c->expectedEpoch;
        };

        llama_model* mdl = llama_model_load_from_file(path.c_str(), mparams);
        if (!mdl || cancelLoad_.load(std::memory_order_acquire) || jobEpoch_.load(std::memory_order_acquire) != epoch) {
            if (mdl) llama_model_free(mdl);
            if (jobEpoch_.load(std::memory_order_acquire) == epoch && !cancelLoad_.load()) {
                std::lock_guard<std::mutex> lock(mutex_);
                errorMessage_ = "llama_model_load_from_file() failed.";
                statusText_ = "Load failed";
                pendingLoadFinished_ = true;
                state_.store(EngineState::Error, std::memory_order_release);
            }
            return;
        }

        llama_context_params cparams = llama_context_default_params();
        cparams.n_ctx = static_cast<uint32_t>(cfg.contextSize);
        cparams.n_batch = 512;
        cparams.n_threads = cfg.threads;
        cparams.n_threads_batch = cfg.threads;

        llama_context* lctx = llama_init_from_model(mdl, cparams);
        if (!lctx) {
            llama_model_free(mdl);
            if (jobEpoch_.load(std::memory_order_acquire) == epoch) {
                std::lock_guard<std::mutex> lock(mutex_);
                errorMessage_ = "llama_init_from_model() failed to allocate KV context.";
                statusText_ = "Context allocation failed";
                pendingLoadFinished_ = true;
                state_.store(EngineState::Error, std::memory_order_release);
            }
            return;
        }

        impl_->model = mdl;
        impl_->ctx = lctx;
        telem.kvTokensCapacity = cparams.n_ctx;
        loadProgress_.store(1.0f, std::memory_order_release);
#else
        EngineTelemetry telem;
        telem.activeBackend = "Preview";
        (void)cfg;
        for (int step = 1; step <= 10; ++step) {
            if (cancelLoad_.load(std::memory_order_acquire) || jobEpoch_.load(std::memory_order_acquire) != epoch) {
                return;
            }
            loadProgress_.store(step / 10.0f, std::memory_order_release);
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
#endif

        if (jobEpoch_.load(std::memory_order_acquire) != epoch) {
            impl_->unloadLocked();
            return;
        }

        std::lock_guard<std::mutex> lock(mutex_);
        loadedPath_ = path;
        loadedMeta_ = std::move(meta);
        telemetry_ = std::move(telem);
        statusText_ = "Model resident in memory (" + loadedMeta_.quantizationLabel + ")";
        pendingLoadFinished_ = true;
        state_.store(EngineState::Ready, std::memory_order_release);
    });
}

void InferenceEngine::startGenerationAsync(const std::vector<ChatTurn>& history, const InferenceConfig& cfg,
                                             const std::string& systemPrompt, bool showThinking) {
    if (state_.load(std::memory_order_acquire) != EngineState::Ready) return;

    const uint64_t epoch = jobEpoch_.fetch_add(1, std::memory_order_acq_rel) + 1;
    cancelGen_.store(false, std::memory_order_release);
    state_.store(EngineState::Generating, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        tokenBuffer_.clear();
        errorMessage_.clear();
        pendingGenFinished_ = false;
        statusText_ = "Generating local response...";
    }

    std::lock_guard<std::mutex> wlock(workerMutex_);
    std::thread prev = std::move(worker_);
    worker_ = std::thread([this, history, cfg, systemPrompt, showThinking, epoch, prev = std::move(prev)]() mutable {
        if (prev.joinable()) prev.join();
        if (jobEpoch_.load(std::memory_order_acquire) != epoch) return;

        std::lock_guard<std::mutex> clock(impl_->ctxMutex);
        std::string activeSysPrompt = systemPrompt.empty() ? kMedicalSystemPrompt : systemPrompt;
        if (showThinking) {
            activeSysPrompt += "\nShow your step-by-step reasoning inside <think>...</think> tags before giving your final answer.";
        } else {
            activeSysPrompt += "\nAnswer directly without outputting <think> or internal reasoning tags.";
        }

        std::string fullAssistantReply;
        auto pushChunk = [&](const std::string& chunk) {
            fullAssistantReply += chunk;
            std::lock_guard<std::mutex> lock(mutex_);
            tokenBuffer_ += chunk;
        };

#if defined(MEDAI_HAS_LIBINFER)
        if (!impl_->ctx) {
            std::lock_guard<std::mutex> lock(mutex_);
            errorMessage_ = "No active libinfer context.";
            pendingGenFinished_ = true;
            state_.store(EngineState::Error, std::memory_order_release);
            return;
        }

        if (cfg.threads > 0) {
            (void)infer_set_threads(impl_->ctx, cfg.threads, 0);
        }

        infer_sampler_params sparams = infer_sampler_default_params();
        sparams.temperature = cfg.temperature;
        sparams.top_k = 40;
        sparams.top_p = 0.92f;
        sparams.min_p = 0.05f;
        sparams.repeat_penalty = 1.08f;
        (void)infer_set_sampler(impl_->ctx, &sparams);

        std::function<void(const std::string&)> pushFn = pushChunk;
        struct StreamState {
            std::function<void(const std::string&)>* push;
            std::atomic<bool>* cancel;
            infer_ctx* ctx;
            bool showThink = false;
            bool inThink = false;
            std::string activeCloseTag;
            std::string pending;
        } st{&pushFn, &cancelGen_, impl_->ctx, showThinking, false, {}, {}};

        auto cb = [](const char* piece, size_t len, void* userData) -> bool {
            auto* s = static_cast<StreamState*>(userData);
            if (s->cancel->load(std::memory_order_acquire)) {
                infer_abort(s->ctx);
                return false;
            }
            if (!piece || len == 0) return true;
            if (s->showThink) {
                (*s->push)(std::string(piece, len));
                return true;
            }

            static constexpr const char* kOpenTags[]  = {"<think>", "<thought>", "<reasoning>", "<|thought|>"};
            static constexpr const char* kCloseTags[] = {"</think>", "</thought>", "</reasoning>", "<|/thought|>"};

            s->pending.append(piece, len);

            while (!s->pending.empty()) {
                if (s->inThink) {
                    size_t endPos = s->pending.find(s->activeCloseTag);
                    if (endPos != std::string::npos) {
                        s->inThink = false;
                        s->pending.erase(0, endPos + s->activeCloseTag.size());
                        size_t first = s->pending.find_first_not_of("\r\n");
                        if (first != std::string::npos) {
                            s->pending.erase(0, first);
                        } else {
                            s->pending.clear();
                        }
                        continue;
                    }
                    if (s->pending.size() > s->activeCloseTag.size() + 8) {
                        s->pending.erase(0, s->pending.size() - s->activeCloseTag.size());
                    }
                    break;
                }

                // Look for any opening think tag in pending
                size_t bestPos = std::string::npos;
                int bestIdx = -1;
                for (int i = 0; i < 4; ++i) {
                    size_t p = s->pending.find(kOpenTags[i]);
                    if (p != std::string::npos && (bestPos == std::string::npos || p < bestPos)) {
                        bestPos = p;
                        bestIdx = i;
                    }
                }
                if (bestPos != std::string::npos) {
                    if (bestPos > 0) {
                        (*s->push)(s->pending.substr(0, bestPos));
                    }
                    s->pending.erase(0, bestPos + std::strlen(kOpenTags[bestIdx]));
                    s->inThink = true;
                    s->activeCloseTag = kCloseTags[bestIdx];
                    continue;
                }

                // Hold back a potential partial '<' prefix at the end of pending
                size_t lastLt = s->pending.rfind('<');
                if (lastLt != std::string::npos && (s->pending.size() - lastLt) < 12) {
                    if (lastLt > 0) {
                        (*s->push)(s->pending.substr(0, lastLt));
                        s->pending.erase(0, lastLt);
                    }
                    break;
                }

                (*s->push)(s->pending);
                s->pending.clear();
            }
            return true;
        };

        // Check if we can reuse the active KV cache prefix via infer_generate_chat_turn_v2()
        bool canReuseKvPrefix = !impl_->cachedTurns.empty() &&
                                activeSysPrompt == impl_->cachedSystemPrompt &&
                                history.size() == impl_->cachedTurns.size() + 1 &&
                                history.back().role == "user" &&
                                std::equal(impl_->cachedTurns.begin(), impl_->cachedTurns.end(), history.begin());

        bool genOk = false;
        if (canReuseKvPrefix) {
            genOk = infer_generate_chat_turn_v2(impl_->ctx, "user", history.back().content.c_str(),
                                                cfg.maxTokens, cb, &st);
        } else {
            (void)infer_memory_clear(impl_->ctx);
            std::vector<infer_chat_msg> msgs;
            msgs.reserve(history.size() + 1);
            msgs.push_back({"system", activeSysPrompt.c_str()});
            for (const auto& turn : history) {
                msgs.push_back({turn.role.c_str(), turn.content.c_str()});
            }
            genOk = infer_generate_chat_v2(impl_->ctx, msgs.data(), msgs.size(), cfg.maxTokens, cb, &st);
        }

        // Flush any remaining buffered non-think text
        if (!st.inThink && !st.pending.empty() && !cancelGen_.load(std::memory_order_acquire)) {
            pushChunk(st.pending);
            st.pending.clear();
        }

        if (genOk && !cancelGen_.load(std::memory_order_acquire)) {
            impl_->cachedSystemPrompt = activeSysPrompt;
            impl_->cachedTurns = history;
            impl_->cachedTurns.push_back({"assistant", fullAssistantReply});
        } else {
            // Invalidate KV history cache on abort or error so next turn resynchronizes cleanly
            impl_->resetKvHistoryLocked();
            if (!cancelGen_.load(std::memory_order_acquire)) {
                char errBuf[512] = {};
                infer_get_last_error(impl_->ctx, errBuf, sizeof(errBuf));
                if (errBuf[0]) {
                    std::lock_guard<std::mutex> lock(mutex_);
                    errorMessage_ = errBuf;
                }
            }
        }

        infer_perf_metrics pm{};
        pm.struct_size = static_cast<uint32_t>(sizeof(pm));
        if (infer_get_perf_metrics(impl_->ctx, &pm)) {
            std::lock_guard<std::mutex> lock(mutex_);
            if (pm.eval_tps > 0.0) telemetry_.evalTps = pm.eval_tps;
            if (pm.prompt_tps > 0.0) telemetry_.promptTps = pm.prompt_tps;
            telemetry_.kvTokensUsed = pm.kv_tokens_used;
            telemetry_.kvTokensCapacity = pm.kv_tokens_capacity;
            telemetry_.gpuLayersOffloaded = pm.gpu_layers_offloaded;
            if (pm.backend_name[0]) telemetry_.activeBackend = pm.backend_name;
        }

#elif defined(MEDAI_HAS_LLAMACPP)
        (void)showThinking;
        if (!impl_->model || !impl_->ctx) {
            std::lock_guard<std::mutex> lock(mutex_);
            errorMessage_ = "No loaded llama.cpp model context.";
            pendingGenFinished_ = true;
            state_.store(EngineState::Error, std::memory_order_release);
            return;
        }

        llama_memory_clear(llama_get_memory(impl_->ctx), true);

        std::vector<llama_chat_message> msgs;
        msgs.reserve(history.size() + 1);
        msgs.push_back({"system", activeSysPrompt.c_str()});
        for (const auto& turn : history) {
            msgs.push_back({turn.role.c_str(), turn.content.c_str()});
        }

        const char* tmpl = llama_model_chat_template(impl_->model, nullptr);
        std::vector<char> formatted(16384, '\0');
        int len = llama_chat_apply_template(tmpl, msgs.data(), msgs.size(), true,
                                            formatted.data(), static_cast<int32_t>(formatted.size()));
        std::string prompt;
        if (len > 0) {
            if (len > static_cast<int>(formatted.size())) {
                formatted.resize(static_cast<size_t>(len) + 1);
                len = llama_chat_apply_template(tmpl, msgs.data(), msgs.size(), true,
                                                formatted.data(), static_cast<int32_t>(formatted.size()));
            }
            prompt.assign(formatted.data(), static_cast<size_t>(len));
        } else {
            prompt = std::string("<|im_start|>system\n") + activeSysPrompt + "<|im_end|>\n";
            for (const auto& t : history) {
                prompt += "<|im_start|>" + t.role + "\n" + t.content + "<|im_end|>\n";
            }
            prompt += "<|im_start|>assistant\n";
        }

        const llama_vocab* vocab = llama_model_get_vocab(impl_->model);
        int nPrompt = -llama_tokenize(vocab, prompt.c_str(), static_cast<int32_t>(prompt.size()),
                                      nullptr, 0, true, true);
        if (nPrompt <= 0) {
            std::lock_guard<std::mutex> lock(mutex_);
            errorMessage_ = "Failed to tokenize prompt.";
            pendingGenFinished_ = true;
            state_.store(EngineState::Error, std::memory_order_release);
            return;
        }

        std::vector<llama_token> promptTokens(static_cast<size_t>(nPrompt));
        if (llama_tokenize(vocab, prompt.c_str(), static_cast<int32_t>(prompt.size()),
                           promptTokens.data(), nPrompt, true, true) < 0) {
            std::lock_guard<std::mutex> lock(mutex_);
            errorMessage_ = "Tokenization buffer error.";
            pendingGenFinished_ = true;
            state_.store(EngineState::Error, std::memory_order_release);
            return;
        }

        auto sparams = llama_sampler_chain_default_params();
        llama_sampler* smpl = llama_sampler_chain_init(sparams);
        llama_sampler_chain_add(smpl, llama_sampler_init_top_k(40));
        llama_sampler_chain_add(smpl, llama_sampler_init_top_p(0.92f, 1));
        llama_sampler_chain_add(smpl, llama_sampler_init_temp(cfg.temperature));
        llama_sampler_chain_add(smpl, llama_sampler_init_dist(LLAMA_DEFAULT_SEED));

        const int batchLimit = 512;
        for (int offset = 0; offset < nPrompt; offset += batchLimit) {
            if (cancelGen_.load(std::memory_order_acquire)) break;
            int chunk = std::min(batchLimit, nPrompt - offset);
            llama_batch batch = llama_batch_get_one(promptTokens.data() + offset, chunk);
            if (llama_decode(impl_->ctx, batch) != 0) {
                llama_sampler_free(smpl);
                std::lock_guard<std::mutex> lock(mutex_);
                errorMessage_ = "llama_decode() failed during prompt evaluation.";
                pendingGenFinished_ = true;
                state_.store(EngineState::Error, std::memory_order_release);
                return;
            }
        }

        auto genStart = std::chrono::steady_clock::now();
        int genCount = 0;
        for (int step = 0; step < cfg.maxTokens && !cancelGen_.load(std::memory_order_acquire); ++step) {
            llama_token nextTok = llama_sampler_sample(smpl, impl_->ctx, -1);
            if (llama_vocab_is_eog(vocab, nextTok)) break;
            llama_sampler_accept(smpl, nextTok);

            char piece[256];
            int pieceLen = llama_token_to_piece(vocab, nextTok, piece, sizeof(piece), 0, true);
            if (pieceLen > 0) {
                pushChunk(std::string(piece, static_cast<size_t>(pieceLen)));
                ++genCount;
            }

            llama_batch nextBatch = llama_batch_get_one(&nextTok, 1);
            if (llama_decode(impl_->ctx, nextBatch) != 0) break;
        }
        auto genEnd = std::chrono::steady_clock::now();
        double sec = std::chrono::duration<double>(genEnd - genStart).count();
        if (sec > 0.01 && genCount > 0) {
            std::lock_guard<std::mutex> lock(mutex_);
            telemetry_.evalTps = genCount / sec;
            telemetry_.kvTokensUsed = static_cast<uint32_t>(nPrompt + genCount);
        }
        llama_sampler_free(smpl);
#else
        (void)history;
        (void)cfg;
        (void)showThinking;
        GgufMetadata meta = loadedMetadata();
        std::string note =
            "In-memory GGUF metadata parsed successfully:\n"
            "• Model: " + meta.modelName + "\n"
            "• Architecture: " + meta.architecture + " (" + meta.quantizationLabel + ")\n"
            "• Tensors: " + std::to_string(meta.tensorCount) +
            " | GGUF v" + std::to_string(meta.version) + "\n\n"
            "Inference backend notice: No GGUF runtime library is linked in this build yet. "
            "Reconfigure CMake with -DMEDAI_LIBINFER_DIR=/path/to/libinfer or "
            "-DMEDAI_LLAMACPP_DIR=/path/to/llama.cpp to enable in-memory token generation.";
        pushChunk(note);
#endif

        if (jobEpoch_.load(std::memory_order_acquire) != epoch) return;
        std::lock_guard<std::mutex> lock(mutex_);
        pendingGenFinished_ = true;
        statusText_ = cancelGen_.load(std::memory_order_acquire) ? "Generation stopped" : "Ready";
        if (state_.load(std::memory_order_acquire) != EngineState::Error) {
            state_.store(EngineState::Ready, std::memory_order_release);
        }
    });
}

void InferenceEngine::requestStop() {
    cancelGen_.store(true, std::memory_order_release);
    impl_->abortActive();
}

EnginePollUpdate InferenceEngine::poll() {
    EnginePollUpdate up;
    std::lock_guard<std::mutex> lock(mutex_);
    up.state = state_.load(std::memory_order_acquire);
    up.loadProgress = loadProgress_.load(std::memory_order_acquire);
    up.statusText = statusText_;
    up.telemetry = telemetry_;
    if (!tokenBuffer_.empty()) {
        up.newTokenChunk = std::move(tokenBuffer_);
        tokenBuffer_.clear();
    }
    if (pendingLoadFinished_) {
        up.loadFinished = true;
        pendingLoadFinished_ = false;
    }
    if (pendingGenFinished_) {
        up.generationFinished = true;
        pendingGenFinished_ = false;
    }
    if (!errorMessage_.empty()) {
        up.hasError = true;
        up.errorMessage = errorMessage_;
        errorMessage_.clear();
    }
    return up;
}

} // namespace medai
