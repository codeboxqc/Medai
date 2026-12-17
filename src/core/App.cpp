#include "core/App.hpp"
#include "core/PathUtf8.hpp"
#include "ui/DrawPrimitives.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

#if defined(_WIN32)
    #include <windows.h>
    #ifdef SendMessage
        #undef SendMessage
    #endif
#else
    #include <csignal>
    #include <sys/types.h>
    #include <sys/wait.h>
    #include <unistd.h>
#endif

namespace medai {

namespace {

constexpr const char* kAppVersion = "v1.1.0";

std::string currentTimeLabel() {
    std::time_t t = std::time(nullptr);
    std::tm tmVal{};
#if defined(_WIN32)
    localtime_s(&tmVal, &t);
#else
    localtime_r(&t, &tmVal);
#endif
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", tmVal.tm_hour, tmVal.tm_min);
    return buf;
}

std::string toUpperAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string toLowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string makeSlugId(const std::string& title) {
    std::string slug;
    for (unsigned char c : title) {
        if (std::isalnum(c)) slug.push_back(static_cast<char>(std::tolower(c)));
        else if (!slug.empty() && slug.back() != '_') slug.push_back('_');
    }
    if (slug.empty()) slug = "custom";
    char suffix[24];
    std::snprintf(suffix, sizeof(suffix), "_%llu",
                  static_cast<unsigned long long>(std::time(nullptr) % 100000ULL));
    return "custom_" + slug + suffix;
}

void drawDomainVectorIcon(SDL_Renderer* r, DomainIcon icon, float ix, float iy, float s, SDL_Color accent) {
    draw::fillCircle(r, ix, iy, 22.0f * s, withAlpha(accent, 34), 28);
    draw::strokeCircle(r, ix, iy, 22.0f * s, 1.5f * s, withAlpha(accent, 160), 28);
    if (icon == DomainIcon::Medical) {
        draw::fillRoundedRect(r, {ix - 9.0f * s, iy - 3.0f * s, 18.0f * s, 6.0f * s}, 2.0f * s, accent);
        draw::fillRoundedRect(r, {ix - 3.0f * s, iy - 9.0f * s, 6.0f * s, 18.0f * s}, 2.0f * s, accent);
    } else if (icon == DomainIcon::Math) {
        draw::strokeCircle(r, ix, iy, 10.0f * s, 2.0f * s, accent, 20);
        draw::fillCircle(r, ix, iy, 3.5f * s, accent, 12);
    } else if (icon == DomainIcon::Physics) {
        draw::strokeArc(r, ix, iy, 13.0f * s, 2.0f * s, 0.2f, 2.9f, accent, 18);
        draw::strokeArc(r, ix, iy, 13.0f * s, 2.0f * s, 3.3f, 6.0f, accent, 18);
        draw::fillCircle(r, ix, iy, 3.5f * s, accent, 12);
    } else if (icon == DomainIcon::MegaScience) {
        draw::fillCircle(r, ix - 5.0f * s, iy - 5.0f * s, 4.0f * s, accent, 14);
        draw::fillCircle(r, ix + 5.0f * s, iy + 5.0f * s, 4.0f * s, accent, 14);
        draw::strokeCircle(r, ix, iy, 12.0f * s, 1.8f * s, withAlpha(accent, 180), 24);
    } else if (icon == DomainIcon::Code) {
        draw::strokeRoundedRect(r, {ix - 11.0f * s, iy - 8.0f * s, 22.0f * s, 16.0f * s}, 3.0f * s, 1.8f * s, accent);
        draw::fillRoundedRect(r, {ix - 7.0f * s, iy - 3.0f * s, 8.0f * s, 2.4f * s}, 1.0f * s, accent);
        draw::fillRoundedRect(r, {ix - 7.0f * s, iy + 2.0f * s, 13.0f * s, 2.4f * s}, 1.0f * s, accent);
    } else {
        for (int k = 0; k < 5; ++k) {
            float a = k * 1.256637f - 1.5708f;
            draw::fillCircle(r, ix + std::cos(a) * 10.5f * s, iy + std::sin(a) * 10.5f * s, 2.6f * s, accent, 10);
        }
        draw::fillCircle(r, ix, iy, 4.0f * s, accent, 12);
    }
}

bool runCancellableCurlDownload(const std::string& url,
                                const std::string& partPath,
                                std::atomic<bool>& cancelFlag,
                                std::atomic<uint64_t>& outBytes) {
    outBytes.store(0, std::memory_order_release);
    std::error_code ec;
    std::filesystem::remove(pathFromUtf8(partPath), ec);

#if defined(_WIN32)
    auto toWide = [](const std::string& utf8) -> std::wstring {
        if (utf8.empty()) return {};
        int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
        if (len <= 0) return {};
        std::wstring w(static_cast<size_t>(len), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), w.data(), len);
        return w;
    };

    std::wstring cmdLine = L"curl.exe -fL -s --connect-timeout 20 -o \"" +
                           toWide(partPath) + L"\" \"" + toWide(url) + L"\"";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};

    if (!CreateProcessW(nullptr, cmdLine.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }

    bool ok = false;
    while (true) {
        DWORD waitRes = WaitForSingleObject(pi.hProcess, 150);
        std::error_code fec;
        auto sz = std::filesystem::file_size(pathFromUtf8(partPath), fec);
        if (!fec) outBytes.store(sz, std::memory_order_release);

        if (waitRes == WAIT_OBJECT_0) {
            DWORD exitCode = 1;
            if (GetExitCodeProcess(pi.hProcess, &exitCode) && exitCode == 0) {
                ok = true;
            }
            break;
        }
        if (cancelFlag.load(std::memory_order_acquire)) {
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 1000);
            ok = false;
            break;
        }
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return ok;
#else
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        const char* argv[] = {
            "curl", "-fL", "-s", "--connect-timeout", "20",
            "-o", partPath.c_str(), url.c_str(), nullptr
        };
        execvp("curl", const_cast<char* const*>(argv));
        _exit(127);
    }

    bool ok = false;
    while (true) {
        int status = 0;
        pid_t r = waitpid(pid, &status, WNOHANG);
        std::error_code fec;
        auto sz = std::filesystem::file_size(pathFromUtf8(partPath), fec);
        if (!fec) outBytes.store(sz, std::memory_order_release);

        if (r == pid) {
            ok = WIFEXITED(status) && (WEXITSTATUS(status) == 0);
            break;
        }
        if (r < 0) {
            ok = false;
            break;
        }
        if (cancelFlag.load(std::memory_order_acquire)) {
            kill(pid, SIGTERM);
            for (int i = 0; i < 10; ++i) {
                if (waitpid(pid, &status, WNOHANG) == pid) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            kill(pid, SIGKILL);
            (void)waitpid(pid, &status, 0);
            ok = false;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    return ok;
#endif
}

} // namespace

bool App::init() {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return false;
    }

    std::string winTitle = std::string("MedAI ") + kAppVersion + " — Local AI Specialist Hub & Builder (SDL3)";
    if (!SDL_CreateWindowAndRenderer(winTitle.c_str(),
                                     1320, 840,
                                     SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY,
                                     &window_, &renderer_)) {
        SDL_Log("SDL_CreateWindowAndRenderer failed: %s", SDL_GetError());
        return false;
    }

    SDL_SetWindowMinimumSize(window_, 780, 580);
    SDL_SetRenderVSync(renderer_, 1);

    displayScale_ = SDL_GetWindowDisplayScale(window_);
    if (displayScale_ <= 0.0f) displayScale_ = 1.0f;

    arrowCursor_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
    handCursor_  = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
    ibeamCursor_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_TEXT);

    const char* rawBase = SDL_GetBasePath();
    baseDir_ = rawBase ? std::string(rawBase) : pathToUtf8(std::filesystem::current_path());

    if (SDL_Environment* env = SDL_GetEnvironment()) {
        SDL_SetEnvironmentVariable(env, "GGML_BACKEND_DIR", baseDir_.c_str(), false);
    }

    settingsStore_.init(baseDir_);
    settings_ = settingsStore_.loadSettings();
    applyTheme(settings_.theme, settings_.accentIndex);

    fonts_.init(renderer_, displayScale_);
    modelMgr_.init(baseDir_);

    domains_ = getDefaultAiDomains();
    auto customDoms = settingsStore_.loadCustomDomains();
    for (auto& cd : customDoms) {
        domains_.push_back(std::move(cd));
    }

    rooms_.resize(domains_.size());
    for (size_t i = 0; i < domains_.size(); ++i) {
        auto savedThreads = settingsStore_.loadThreads(domains_[i].id);
        for (const auto& tr : savedThreads) {
            ChatThreadState ts;
            ts.id = tr.id;
            ts.title = tr.title;
            ts.updatedAt = tr.updatedAt;
            for (const auto& m : tr.messages) {
                ts.messages.push_back({m.role == "user", m.text, m.modelName, m.timestamp, false});
            }
            rooms_[i].threads.push_back(std::move(ts));
        }
        rooms_[i].nextThreadCounter = static_cast<int>(rooms_[i].threads.size()) + 1;
        rooms_[i].activeThreadIdx = 0;
    }

    inHub_ = true;

    std::vector<DropdownItem> themeItems;
    for (int i = 0; i < static_cast<int>(ThemeId::Count); ++i) {
        themeItems.push_back({themeName(static_cast<ThemeId>(i)), ""});
    }
    themeDropdown_.setItems(std::move(themeItems));
    themeDropdown_.setSelectedIndex(static_cast<int>(settings_.theme));

    refreshModelList();
    hwReport_ = engine_.queryHardwareReport();
    refreshFitPlan();

    memSnap_ = querySystemMemory();
    composer_.setFocused(window_, true);
    running_ = true;
    return true;
}

void App::refreshModelList() {
    modelMgr_.refresh();
    std::vector<DropdownItem> items;
    items.reserve(modelMgr_.models().size());
    for (const auto& m : modelMgr_.models()) {
        std::string sub = formatBytes(m.meta.fileSizeBytes) + " · " +
                          m.meta.architecture + " · " + m.meta.quantizationLabel;
        items.push_back({m.filename, std::move(sub)});
    }
    int prevIdx = modelDropdown_.selectedIndex();
    modelDropdown_.setItems(std::move(items));
    if (prevIdx < 0 && !modelMgr_.models().empty()) {
        modelDropdown_.setSelectedIndex(0);
    }
    refreshFitPlan();
}

void App::refreshFitPlan() {
    std::string targetPath = engine_.loadedModelPath();
    if (targetPath.empty()) {
        int idx = modelDropdown_.selectedIndex();
        if (idx >= 0 && idx < static_cast<int>(modelMgr_.models().size())) {
            targetPath = modelMgr_.models()[static_cast<size_t>(idx)].fullPath;
        }
    }
    if (!targetPath.empty()) {
        activeFitPath_ = targetPath;
        activeFitPlan_ = engine_.inspectModelFit(targetPath, settings_.contextSize);
    } else {
        activeFitPath_.clear();
        activeFitPlan_ = GgufFitPlan{};
    }
}

void App::applyTheme(ThemeId id, int accentIdx) {
    settings_.theme = id;
    settings_.accentIndex = accentIdx;
    theme_ = buildTheme(id, accentIdx);
    if (!inHub_ && activeDomainIdx_ >= 0 && activeDomainIdx_ < static_cast<int>(domains_.size())) {
        // Allow userswatch to override or keep domain accent if unchanged
    }
    settingsStore_.saveSettings(settings_);
}

void App::applyDomainUiBranding(const AiDomainProfile& dom) {
    if (dom.icon == DomainIcon::Medical && !dom.isCustom) {
        chat_.setDomainLabels("MEDICAL QUESTION", "AI MEDICAL EXPLANATION", "Your Local Medical AI Assistant", true);
    } else if (dom.icon == DomainIcon::Math && !dom.isCustom) {
        chat_.setDomainLabels("MATHEMATICAL QUESTION", "AI MATH EXPLANATION", "Your Local Mathematics AI", false);
    } else if (dom.icon == DomainIcon::Physics && !dom.isCustom) {
        chat_.setDomainLabels("PHYSICS QUESTION", "AI PHYSICS EXPLANATION", "Your Local Physics AI", false);
    } else if (dom.icon == DomainIcon::MegaScience && !dom.isCustom) {
        chat_.setDomainLabels("SCIENCE QUESTION", "AI SCIENCE EXPLANATION", "Your Local MegaScience AI", false);
    } else {
        std::string up = toUpperAscii(dom.title);
        chat_.setDomainLabels(up + " PROMPT", "AI " + up + " RESPONSE", "Local Specialist: " + dom.title,
                              dom.icon == DomainIcon::Medical);
    }
    composer_.setDomain(dom.icon);
    theme_.accent = dom.accent;
    theme_.accentSoft = withAlpha(theme_.accent, 42);
    theme_.selectionBg = SDL_Color{dom.accent.r, dom.accent.g, dom.accent.b, 92};
}

void App::syncActiveChatToRoom() {
    if (activeDomainIdx_ < 0 || activeDomainIdx_ >= static_cast<int>(rooms_.size())) return;
    auto& rw = rooms_[static_cast<size_t>(activeDomainIdx_)];
    if (rw.threads.empty()) {
        rw.threads.push_back({"thread_1", "Session 1", currentTimeLabel(), {}});
        rw.activeThreadIdx = 0;
    }
    int tidx = std::clamp(rw.activeThreadIdx, 0, static_cast<int>(rw.threads.size()) - 1);
    auto& th = rw.threads[static_cast<size_t>(tidx)];
    th.messages = chat_.messages();
    th.updatedAt = currentTimeLabel();
    for (const auto& m : th.messages) {
        if (m.isUser && !m.text.empty()) {
            std::string snip = m.text.substr(0, std::min<size_t>(28, m.text.size()));
            size_t nl = snip.find('\n');
            if (nl != std::string::npos) snip.resize(nl);
            if (!snip.empty()) th.title = snip;
            break;
        }
    }
}

void App::loadActiveThreadIntoChat() {
    if (activeDomainIdx_ < 0 || activeDomainIdx_ >= static_cast<int>(rooms_.size())) return;
    auto& rw = rooms_[static_cast<size_t>(activeDomainIdx_)];
    if (rw.threads.empty()) {
        rw.threads.push_back({"thread_1", "Session 1", currentTimeLabel(), {}});
        rw.activeThreadIdx = 0;
    }
    rw.activeThreadIdx = std::clamp(rw.activeThreadIdx, 0, static_cast<int>(rw.threads.size()) - 1);
    chat_.setMessages(rw.threads[static_cast<size_t>(rw.activeThreadIdx)].messages);
}

void App::createNewThreadInActiveRoom() {
    if (engine_.state() == EngineState::Generating) {
        showToast("Stop active generation before starting a new chat");
        return;
    }
    syncActiveChatToRoom();
    auto& rw = rooms_[static_cast<size_t>(activeDomainIdx_)];
    int num = rw.nextThreadCounter++;
    ChatThreadState nt;
    nt.id = "thread_" + std::to_string(num) + "_" + std::to_string(std::time(nullptr) % 10000);
    nt.title = "Session " + std::to_string(num);
    nt.updatedAt = currentTimeLabel();
    rw.threads.push_back(std::move(nt));
    rw.activeThreadIdx = static_cast<int>(rw.threads.size()) - 1;
    chat_.clearMessages();
    saveChatHistory();
    showThreadsPopup_ = false;
    showToast("Started new chat session");
}

void App::switchThreadInActiveRoom(int threadIdx) {
    if (engine_.state() == EngineState::Generating) return;
    syncActiveChatToRoom();
    auto& rw = rooms_[static_cast<size_t>(activeDomainIdx_)];
    if (threadIdx >= 0 && threadIdx < static_cast<int>(rw.threads.size())) {
        rw.activeThreadIdx = threadIdx;
        loadActiveThreadIntoChat();
        saveChatHistory();
    }
    showThreadsPopup_ = false;
}

void App::deleteThreadInActiveRoom(int threadIdx) {
    if (engine_.state() == EngineState::Generating) return;
    auto& rw = rooms_[static_cast<size_t>(activeDomainIdx_)];
    if (threadIdx < 0 || threadIdx >= static_cast<int>(rw.threads.size())) return;
    settingsStore_.removeKvCheckpoint(domains_[static_cast<size_t>(activeDomainIdx_)].id,
                                      rw.threads[static_cast<size_t>(threadIdx)].id);
    rw.threads.erase(rw.threads.begin() + threadIdx);
    if (rw.threads.empty()) {
        rw.threads.push_back({"thread_1", "Session 1", currentTimeLabel(), {}});
        rw.activeThreadIdx = 0;
    } else if (rw.activeThreadIdx >= static_cast<int>(rw.threads.size())) {
        rw.activeThreadIdx = static_cast<int>(rw.threads.size()) - 1;
    }
    loadActiveThreadIntoChat();
    saveChatHistory();
    showToast("Deleted chat session");
}

void App::saveActiveKvCheckpoint() {
    if (engine_.state() != EngineState::Ready) {
        showToast("Model must be Ready to save a KV checkpoint");
        return;
    }
    syncActiveChatToRoom();
    const auto& dom = domains_[static_cast<size_t>(activeDomainIdx_)];
    const auto& rw = rooms_[static_cast<size_t>(activeDomainIdx_)];
    const auto& th = rw.threads[static_cast<size_t>(rw.activeThreadIdx)];
    std::string path = settingsStore_.kvCheckpointPath(dom.id, th.id);
    if (engine_.saveKvCheckpoint(path)) {
        saveChatHistory();
        showToast("Saved KV-Cache Checkpoint for " + th.title);
    } else {
        showToast("KV-Cache save unavailable (generate at least 1 turn first)");
    }
}

void App::restoreActiveKvCheckpoint() {
    if (engine_.state() != EngineState::Ready) {
        showToast("Load the room's model before restoring KV cache");
        return;
    }
    syncActiveChatToRoom();
    const auto& dom = domains_[static_cast<size_t>(activeDomainIdx_)];
    const auto& rw = rooms_[static_cast<size_t>(activeDomainIdx_)];
    const auto& th = rw.threads[static_cast<size_t>(rw.activeThreadIdx)];
    std::string path = settingsStore_.kvCheckpointPath(dom.id, th.id);
    if (!settingsStore_.hasKvCheckpoint(dom.id, th.id)) {
        showToast("No saved KV checkpoint for this chat thread yet");
        return;
    }
    std::vector<ChatTurn> turns;
    for (const auto& m : th.messages) {
        turns.push_back({m.isUser ? "user" : "assistant", m.text});
    }
    if (engine_.loadKvCheckpoint(path, turns, dom.systemPrompt)) {
        showToast("Restored KV-Cache Checkpoint instantaneously!");
    } else {
        showToast("KV checkpoint mismatch with loaded model");
    }
}

void App::loadSelectedModel() {
    int idx = modelDropdown_.selectedIndex();
    const auto& models = modelMgr_.models();
    if (idx < 0 || idx >= static_cast<int>(models.size())) {
        startModelDownload();
        return;
    }

    const auto& chosen = models[static_cast<size_t>(idx)];
    settings_.lastModel = chosen.filename;
    settingsStore_.saveSettings(settings_);
    refreshFitPlan();

    if (engine_.isSameModelLoaded(chosen.fullPath)) {
        inHub_ = false;
        return;
    }

    InferenceConfig cfg;
    cfg.contextSize = settings_.contextSize;
    cfg.gpuLayers   = settings_.gpuLayers;
    cfg.threads     = settings_.threads;
    cfg.temperature = settings_.temperature;
    cfg.maxTokens   = settings_.maxTokens;
    engine_.loadModelAsync(chosen.fullPath, cfg);
}

void App::cancelActiveDownload() {
    if (!downloadingModel_.load(std::memory_order_acquire)) return;
    cancelDownload_.store(true, std::memory_order_release);
}

void App::startModelDownload() {
    if (downloadingModel_.load(std::memory_order_acquire)) {
        showToast("Already downloading model...");
        return;
    }
    const auto& dom = domains_[static_cast<size_t>(activeDomainIdx_)];
    if (dom.downloadUrl.empty()) {
        showToast("Model \"" + dom.modelFilename + "\" not found in /models/ (no URL configured)");
        return;
    }
    if (downloadThread_.joinable()) {
        downloadThread_.join();
    }
    downloadTargetFilename_ = dom.modelFilename;
    cancelDownload_.store(false, std::memory_order_release);
    downloadingModel_.store(true, std::memory_order_release);
    downloadFinished_.store(false, std::memory_order_release);
    downloadedBytes_.store(0, std::memory_order_release);
    downloadOk_ = false;
    showToast("Downloading " + dom.modelFilename + "...");

    std::filesystem::path destPath = pathFromUtf8(modelMgr_.modelsDirectory()) /
                                     pathFromUtf8(dom.modelFilename);
    std::string dest = pathToUtf8(destPath);
    std::string part = dest + ".part";
    std::string url = dom.downloadUrl;

    downloadThread_ = std::thread([this, dest, part, url]() {
        bool ok = runCancellableCurlDownload(url, part, cancelDownload_, downloadedBytes_);
        std::error_code ec;
        if (ok && !cancelDownload_.load(std::memory_order_acquire)) {
            GgufMetadata check = inspectGgufFile(part);
            if (check.valid) {
                std::filesystem::rename(pathFromUtf8(part), pathFromUtf8(dest), ec);
                ok = !ec;
            } else {
                ok = false;
            }
        }
        if (!ok) {
            std::filesystem::remove(pathFromUtf8(part), ec);
        }
        downloadOk_ = ok;
        downloadingModel_.store(false, std::memory_order_release);
        downloadFinished_.store(true, std::memory_order_release);
    });
}

void App::selectDomain(int idx) {
    if (idx < 0 || idx >= static_cast<int>(domains_.size())) return;

    syncActiveChatToRoom();
    activeDomainIdx_ = idx;
    if (rooms_.size() < domains_.size()) rooms_.resize(domains_.size());
    loadActiveThreadIntoChat();

    searchQuery_.clear();
    chat_.setSearchQuery("");
    showThreadsPopup_ = false;

    const auto& dom = domains_[static_cast<size_t>(idx)];
    applyDomainUiBranding(dom);

    // Check if modelFilename is a direct existing path or inside /models/
    int modelIdx = modelMgr_.findIndexByFilename(dom.modelFilename);
    if (modelIdx >= 0) {
        modelDropdown_.setSelectedIndex(modelIdx);
        loadSelectedModel();
    } else {
        std::error_code ec;
        if (std::filesystem::exists(pathFromUtf8(dom.modelFilename), ec)) {
            if (engine_.isSameModelLoaded(dom.modelFilename)) {
                inHub_ = false;
                return;
            }
            InferenceConfig cfg{settings_.contextSize, settings_.gpuLayers, settings_.threads,
                                settings_.temperature, settings_.maxTokens};
            engine_.loadModelAsync(dom.modelFilename, cfg);
        } else {
            startModelDownload();
        }
    }
}

void App::openRoomBuilder(int editDomainIdx) {
    builder_ = RoomBuilderForm{};
    builder_.editingDomainIdx = editDomainIdx;
    builder_.activeField = 0;

    if (editDomainIdx >= 0 && editDomainIdx < static_cast<int>(domains_.size())) {
        const auto& d = domains_[static_cast<size_t>(editDomainIdx)];
        builder_.fields[0] = d.title;
        builder_.fields[1] = d.badge;
        builder_.fields[2] = d.description;
        builder_.fields[3] = d.modelFilename;
        builder_.fields[4] = d.downloadUrl;
        builder_.fields[5] = d.systemPrompt;
        builder_.icon = d.icon;
        const auto& presets = getAccentPresets();
        for (int i = 0; i < 6; ++i) {
            if (presets[i].primary.r == d.accent.r && presets[i].primary.g == d.accent.g) {
                builder_.accentIdx = i;
                break;
            }
        }
    } else {
        builder_.fields[0] = "Coding Architect";
        builder_.fields[1] = "CUSTOM LOCAL GGUF";
        builder_.fields[2] = "Software architecture, C++20/Python debugging, algorithms, and clean code generation.";
        builder_.fields[3] = modelMgr_.models().empty() ? "my-custom-model.gguf" : modelMgr_.models()[0].filename;
        builder_.fields[4] = "";
        builder_.fields[5] = "You are an expert, friendly local AI specialist. Answer clearly, accurately, and concisely.";
        builder_.accentIdx = 3;
        builder_.icon = DomainIcon::Code;
    }

    showRoomBuilder_ = true;
    SDL_StartTextInput(window_);
}

void App::saveRoomFromBuilder() {
    auto trim = [](std::string s) {
        size_t a = s.find_first_not_of(" \t\r\n");
        if (a == std::string::npos) return std::string{};
        size_t b = s.find_last_not_of(" \t\r\n");
        return s.substr(a, b - a + 1);
    };

    std::string title = trim(builder_.fields[0]);
    std::string badge = trim(builder_.fields[1]);
    std::string desc  = trim(builder_.fields[2]);
    std::string model = trim(builder_.fields[3]);
    std::string url   = trim(builder_.fields[4]);
    std::string sys   = trim(builder_.fields[5]);

    if (title.empty() || model.empty()) {
        showToast("Room Title and GGUF Model Filename are required");
        return;
    }
    if (badge.empty()) badge = "CUSTOM SPECIALIST";
    if (desc.empty())  desc = "Custom local GGUF specialist room.";
    if (sys.empty())   sys = "You are " + title + ", a helpful local AI assistant.";

    const auto& presets = getAccentPresets();
    SDL_Color acc = presets[std::clamp(builder_.accentIdx, 0, 5)].primary;

    if (builder_.editingDomainIdx >= 0 && builder_.editingDomainIdx < static_cast<int>(domains_.size())) {
        auto& d = domains_[static_cast<size_t>(builder_.editingDomainIdx)];
        d.title = title;
        d.badge = badge;
        d.description = desc;
        d.modelFilename = model;
        d.downloadUrl = url;
        d.systemPrompt = sys;
        d.accent = acc;
        d.icon = builder_.icon;
        showToast("Updated specialist room: " + title);
    } else {
        AiDomainProfile nd;
        nd.id = makeSlugId(title);
        nd.title = title;
        nd.badge = badge;
        nd.description = desc;
        nd.modelFilename = model;
        nd.downloadUrl = url;
        nd.systemPrompt = sys;
        nd.accent = acc;
        nd.icon = builder_.icon;
        nd.isCustom = true;
        domains_.push_back(std::move(nd));

        RoomWorkspace rw;
        rw.threads.push_back({"thread_1", "Session 1", currentTimeLabel(), {}});
        rooms_.push_back(std::move(rw));
        showToast("Created new AI Specialist Room: " + title);
    }

    settingsStore_.saveCustomDomains(domains_);
    showRoomBuilder_ = false;
}

void App::deleteCustomDomain(int domainIdx) {
    if (domainIdx < 0 || domainIdx >= static_cast<int>(domains_.size())) return;
    if (!domains_[static_cast<size_t>(domainIdx)].isCustom) return;
    std::string removedTitle = domains_[static_cast<size_t>(domainIdx)].title;
    domains_.erase(domains_.begin() + domainIdx);
    if (domainIdx < static_cast<int>(rooms_.size())) {
        rooms_.erase(rooms_.begin() + domainIdx);
    }
    if (activeDomainIdx_ >= static_cast<int>(domains_.size())) {
        activeDomainIdx_ = 0;
    }
    settingsStore_.saveCustomDomains(domains_);
    showRoomBuilder_ = false;
    showToast("Removed custom room: " + removedTitle);
}

bool App::handleRoomBuilderEvent(const SDL_Event& ev) {
    if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_RIGHT) {
        float mx = ev.button.x, my = ev.button.y;
        for (int i = 0; i < 6; ++i) {
            if (draw::pointInRect(mx, my, builderFieldRects_[i])) {
                builder_.activeField = i;
                char* clip = SDL_GetClipboardText();
                if (clip) {
                    builder_.fields[i] += sanitizeDisplayText(clip);
                    SDL_free(clip);
                }
                return true;
            }
        }
        return true;
    }

    if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) {
        float mx = ev.button.x, my = ev.button.y;
        if (!draw::pointInRect(mx, my, builderBoxRect_)) {
            showRoomBuilder_ = false;
            return true;
        }
        for (int i = 0; i < 6; ++i) {
            if (draw::pointInRect(mx, my, builderFieldRects_[i])) {
                builder_.activeField = i;
                SDL_StartTextInput(window_);
                return true;
            }
        }
        if (draw::pointInRect(mx, my, builderPickModelBtn_)) {
            refreshModelList();
            const auto& models = modelMgr_.models();
            if (models.empty()) {
                showToast("No .gguf files in /models/ yet — type a name + URL or click Browse");
            } else {
                int cur = modelMgr_.findIndexByFilename(builder_.fields[3]);
                int nxt = (cur + 1) % static_cast<int>(models.size());
                builder_.fields[3] = models[static_cast<size_t>(nxt)].filename;
            }
            return true;
        }
        if (draw::pointInRect(mx, my, builderBrowseGgufBtn_)) {
            static const SDL_DialogFileFilter ggufFilter[] = {{"GGUF Models", "gguf"}, {"All files", "*"}};
            SDL_ShowOpenFileDialog(
                [](void* userdata, const char* const* filelist, int) {
                    auto* self = static_cast<App*>(userdata);
                    if (!filelist || !filelist[0]) return;
                    std::filesystem::path chosen = pathFromUtf8(filelist[0]);
                    std::string baseName = pathToUtf8(chosen.filename());
                    if (self->modelMgr_.findIndexByFilename(baseName) >= 0) {
                        self->builder_.fields[3] = baseName;
                    } else {
                        self->builder_.fields[3] = filelist[0];
                    }
                },
                this, window_, ggufFilter, 2, modelMgr_.modelsDirectory().c_str(), false
            );
            return true;
        }
        for (int i = 0; i < 6; ++i) {
            if (draw::pointInRect(mx, my, builderAccentRects_[i])) {
                builder_.accentIdx = i;
                return true;
            }
            if (draw::pointInRect(mx, my, builderIconRects_[i])) {
                builder_.icon = domainIconFromInt(i);
                return true;
            }
        }
        if (draw::pointInRect(mx, my, builderPromptClearBtn_)) {
            builder_.fields[5].clear();
            builder_.activeField = 5;
            showToast("Cleared system prompt");
            return true;
        }
        if (draw::pointInRect(mx, my, builderPromptCopyBtn_)) {
            SDL_SetClipboardText(builder_.fields[5].c_str());
            builder_.activeField = 5;
            showToast("Copied system prompt");
            return true;
        }
        if (draw::pointInRect(mx, my, builderPromptPasteBtn_)) {
            char* clip = SDL_GetClipboardText();
            if (clip) {
                std::string pasted = sanitizeDisplayText(clip);
                SDL_free(clip);
                builder_.fields[5] += pasted;
                builder_.activeField = 5;
                showToast("Pasted into system prompt");
            }
            return true;
        }
        if (draw::pointInRect(mx, my, builderSaveBtn_)) {
            saveRoomFromBuilder();
            return true;
        }
        if (draw::pointInRect(mx, my, builderCancelBtn_)) {
            showRoomBuilder_ = false;
            return true;
        }
        if (builder_.editingDomainIdx >= 0 && draw::pointInRect(mx, my, builderDeleteBtn_)) {
            deleteCustomDomain(builder_.editingDomainIdx);
            return true;
        }
        return true;
    }

    if (ev.type == SDL_EVENT_TEXT_INPUT && ev.text.text) {
        int f = std::clamp(builder_.activeField, 0, 5);
        std::string clean = sanitizeDisplayText(ev.text.text);
        // Strip accidental newlines in single-line fields 0..4
        if (f < 5) {
            clean.erase(std::remove(clean.begin(), clean.end(), '\n'), clean.end());
        }
        builder_.fields[static_cast<size_t>(f)] += clean;
        return true;
    }

    if (ev.type == SDL_EVENT_KEY_DOWN) {
        bool ctrl = (ev.key.mod & SDL_KMOD_CTRL) || (ev.key.mod & SDL_KMOD_GUI);
        bool shift = (ev.key.mod & SDL_KMOD_SHIFT);
        int f = std::clamp(builder_.activeField, 0, 5);
        auto& str = builder_.fields[static_cast<size_t>(f)];

        if (ev.key.key == SDLK_ESCAPE) {
            showRoomBuilder_ = false;
            return true;
        }
        if (ev.key.key == SDLK_TAB) {
            builder_.activeField = shift ? ((f + 5) % 6) : ((f + 1) % 6);
            return true;
        }
        if (ev.key.key == SDLK_RETURN || ev.key.key == SDLK_KP_ENTER) {
            if (f == 5 && shift) {
                str.push_back('\n');
            } else if (ctrl || f != 5) {
                saveRoomFromBuilder();
            } else {
                str.push_back('\n');
            }
            return true;
        }
        if (ev.key.key == SDLK_BACKSPACE) {
            if (ctrl) {
                str.clear();
            } else if (!str.empty()) {
                size_t prev = utf8Prev(str, str.size());
                str.erase(prev);
            }
            return true;
        }
        if (ctrl && ev.key.key == SDLK_V) {
            char* clip = SDL_GetClipboardText();
            if (clip) {
                std::string clean = sanitizeDisplayText(clip);
                if (f < 5) clean.erase(std::remove(clean.begin(), clean.end(), '\n'), clean.end());
                str += clean;
                SDL_free(clip);
            }
            return true;
        }
        if (ctrl && ev.key.key == SDLK_C && !str.empty()) {
            SDL_SetClipboardText(str.c_str());
            return true;
        }
        return true;
    }

    return true;
}

void App::ingestTextFileToChat(const std::string& path) {
    std::ifstream in(pathFromUtf8(path), std::ios::binary);
    if (!in.is_open()) {
        showToast("Could not read file: " + pathToUtf8(pathFromUtf8(path).filename()));
        return;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    std::string content = ss.str();
    if (content.empty()) {
        showToast("Dropped file is empty");
        return;
    }
    if (content.size() > 20000) {
        content.resize(20000);
        content += "\n\n[Truncated at 20 KB]";
    }
    std::string fname = pathToUtf8(pathFromUtf8(path).filename());
    {
        std::lock_guard<std::mutex> lock(fileMutex_);
        pendingFilePrompt_ = "Please analyze the following file (" + fname + "):\n\n" + content;
    }
    if (inHub_ && engine_.state() != EngineState::Ready && engine_.state() != EngineState::Loading) {
        selectDomain(activeDomainIdx_);
    } else if (inHub_ && engine_.state() == EngineState::Ready) {
        inHub_ = false;
    }
}

void App::handleDroppedFile(const std::string& path) {
    if (path.empty()) return;
    std::string ext = toLowerAscii(pathToUtf8(pathFromUtf8(path).extension()));
    if (ext == ".gguf") {
        GgufMetadata meta = inspectGgufFile(path);
        if (!meta.valid) {
            showToast("Invalid .gguf header in dropped file");
            return;
        }
        if (showRoomBuilder_) {
            std::string baseName = pathToUtf8(pathFromUtf8(path).filename());
            builder_.fields[3] = (modelMgr_.findIndexByFilename(baseName) >= 0) ? baseName : path;
            showToast("Selected GGUF for custom room: " + baseName);
            return;
        }
        applyDomainUiBranding(domains_[static_cast<size_t>(activeDomainIdx_)]);
        loadActiveThreadIntoChat();
        InferenceConfig cfg{settings_.contextSize, settings_.gpuLayers, settings_.threads,
                            settings_.temperature, settings_.maxTokens};
        engine_.loadModelAsync(path, cfg);
        showToast("Loading dropped GGUF: " + pathToUtf8(pathFromUtf8(path).filename()));
    } else {
        ingestTextFileToChat(path);
    }
}

void App::sendUserQuestion(const std::string& rawQuestion) {
    size_t first = rawQuestion.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return;
    size_t last = rawQuestion.find_last_not_of(" \t\r\n");
    std::string question = rawQuestion.substr(first, last - first + 1);

    if (engine_.state() != EngineState::Ready) {
        showToast("Load a GGUF model before asking a question");
        return;
    }

    if (!searchQuery_.empty()) {
        searchQuery_.clear();
        chat_.setSearchQuery("");
    }

    chat_.appendMessage({true, question, "", currentTimeLabel(), false});

    std::vector<ChatTurn> turns;
    turns.reserve(chat_.messages().size());
    for (const auto& m : chat_.messages()) {
        turns.push_back({m.isUser ? "user" : "assistant", m.text});
    }

    auto meta = engine_.loadedMetadata();
    chat_.appendMessage({false, "", meta.modelName, currentTimeLabel(), true});
    chat_.scrollToBottom();

    genChunks_ = 0;
    genElapsed_ = 0.0f;

    InferenceConfig cfg;
    cfg.contextSize = settings_.contextSize;
    cfg.gpuLayers   = settings_.gpuLayers;
    cfg.threads     = settings_.threads;
    cfg.temperature = settings_.temperature;
    cfg.maxTokens   = settings_.maxTokens;
    const std::string& sysPrompt = domains_[static_cast<size_t>(activeDomainIdx_)].systemPrompt;
    engine_.startGenerationAsync(turns, cfg, sysPrompt, settings_.showThinking);
}

void App::regenerateFromMessage(int msgIdx) {
    if (engine_.state() != EngineState::Ready) return;
    auto msgs = chat_.messages();
    if (msgIdx < 0 || msgIdx >= static_cast<int>(msgs.size()) || msgs[static_cast<size_t>(msgIdx)].isUser) return;

    msgs.resize(static_cast<size_t>(msgIdx));
    chat_.setMessages(std::move(msgs));

    std::vector<ChatTurn> turns;
    turns.reserve(chat_.messages().size());
    for (const auto& m : chat_.messages()) {
        turns.push_back({m.isUser ? "user" : "assistant", m.text});
    }

    auto meta = engine_.loadedMetadata();
    chat_.appendMessage({false, "", meta.modelName, currentTimeLabel(), true});
    chat_.scrollToBottom();

    genChunks_ = 0;
    genElapsed_ = 0.0f;

    InferenceConfig cfg;
    cfg.contextSize = settings_.contextSize;
    cfg.gpuLayers   = settings_.gpuLayers;
    cfg.threads     = settings_.threads;
    cfg.temperature = settings_.temperature;
    cfg.maxTokens   = settings_.maxTokens;
    const std::string& sysPrompt = domains_[static_cast<size_t>(activeDomainIdx_)].systemPrompt;
    engine_.startGenerationAsync(turns, cfg, sysPrompt, settings_.showThinking);
}

void App::saveChatHistory() {
    if (activeDomainIdx_ < 0 || activeDomainIdx_ >= static_cast<int>(domains_.size())) return;
    syncActiveChatToRoom();
    const auto& rw = rooms_[static_cast<size_t>(activeDomainIdx_)];

    std::vector<ChatThreadRecord> outThreads;
    outThreads.reserve(rw.threads.size());
    for (const auto& ts : rw.threads) {
        ChatThreadRecord tr;
        tr.id = ts.id;
        tr.title = ts.title;
        tr.updatedAt = ts.updatedAt;
        for (const auto& m : ts.messages) {
            if (!m.text.empty()) {
                tr.messages.push_back({m.isUser ? "user" : "assistant", m.text, m.modelName, m.timestamp});
            }
        }
        outThreads.push_back(std::move(tr));
    }
    settingsStore_.saveThreads(outThreads, domains_[static_cast<size_t>(activeDomainIdx_)].id);
}

void App::exportCurrentChat() {
    const auto& msgs = chat_.messages();
    if (msgs.empty()) {
        showToast("Nothing to export in this session");
        return;
    }
    std::filesystem::path outPath = pathFromUtf8(settingsStore_.configDir()) /
                                    pathFromUtf8("export_" + domains_[static_cast<size_t>(activeDomainIdx_)].id + ".md");
    std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        showToast("Failed to write export file");
        return;
    }
    out << "# " << domains_[static_cast<size_t>(activeDomainIdx_)].title << " — Conversation Export\n\n";
    for (const auto& m : msgs) {
        out << (m.isUser ? "## User\n" : "## AI\n") << m.text << "\n\n";
    }
    showToast("Exported to " + pathToUtf8(outPath.filename()));
}

void App::openTextFileDialog() {
    static const SDL_DialogFileFilter filters[] = {
        {"Text & Code files", "txt;md;csv;log;json;cpp;hpp;h;c;py;js;ts;xml;yaml"},
        {"GGUF Models", "gguf"},
        {"All files", "*"}
    };
    SDL_ShowOpenFileDialog(
        [](void* userdata, const char* const* filelist, int filter) {
            (void)filter;
            auto* self = static_cast<App*>(userdata);
            if (!filelist || !filelist[0]) return;
            self->handleDroppedFile(filelist[0]);
        },
        this, window_, filters, 3, nullptr, false
    );
}

void App::showToast(const std::string& msg) {
    toastText_ = msg;
    toastTimer_ = 2.8f;
}

void App::run() {
    Uint64 prev = SDL_GetPerformanceCounter();
    const double freq = static_cast<double>(SDL_GetPerformanceFrequency());

    while (running_) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            handleEvent(ev);
        }

        Uint64 now = SDL_GetPerformanceCounter();
        float dt = static_cast<float>((now - prev) / freq);
        prev = now;

        if (dt < 0.004f) {
            SDL_Delay(4);
            Uint64 afterDelay = SDL_GetPerformanceCounter();
            dt += static_cast<float>((afterDelay - now) / freq);
            prev = afterDelay;
        }

        update(dt);
        render();
    }
}

void App::handleEvent(const SDL_Event& ev) {
    if (ev.type == SDL_EVENT_QUIT) {
        running_ = false;
        return;
    }

    if (ev.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED || ev.type == SDL_EVENT_WINDOW_RESIZED) {
        displayScale_ = SDL_GetWindowDisplayScale(window_);
        if (displayScale_ <= 0.0f) displayScale_ = 1.0f;
        fonts_.setDisplayScale(displayScale_);
    }

    if (ev.type == SDL_EVENT_MOUSE_MOTION) {
        mouseX_ = ev.motion.x;
        mouseY_ = ev.motion.y;
    }

    // Drag & Drop support across all screens
    if (ev.type == SDL_EVENT_DROP_BEGIN) {
        dragHovering_ = true;
        return;
    }
    if (ev.type == SDL_EVENT_DROP_COMPLETE) {
        dragHovering_ = false;
        return;
    }
    if (ev.type == SDL_EVENT_DROP_FILE) {
        dragHovering_ = false;
        if (ev.drop.data) {
            handleDroppedFile(ev.drop.data);
        }
        return;
    }

    // Custom AI Room Builder modal consumes input first when active
    if (showRoomBuilder_) {
        handleRoomBuilderEvent(ev);
        return;
    }

    // Hardware & GGUF Fit Inspector modal
    if (showHwInspector_) {
        if (ev.type == SDL_EVENT_KEY_DOWN && ev.key.key == SDLK_ESCAPE) {
            showHwInspector_ = false;
            return;
        }
        if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) {
            showHwInspector_ = false;
            return;
        }
        return;
    }

    // Global shortcuts (Esc, Ctrl+C selection, Ctrl+F search, Ctrl+N new chat)
    if (ev.type == SDL_EVENT_KEY_DOWN) {
        bool ctrl = (ev.key.mod & SDL_KMOD_CTRL) || (ev.key.mod & SDL_KMOD_GUI);
        if (ctrl && ev.key.key == SDLK_F && !inHub_) {
            searchFocused_ = true;
            composer_.setFocused(window_, false);
            SDL_StartTextInput(window_);
            return;
        }
        if (ctrl && ev.key.key == SDLK_N && !inHub_) {
            createNewThreadInActiveRoom();
            return;
        }
        if (ev.key.key == SDLK_ESCAPE) {
            modelDropdown_.close();
            themeDropdown_.close();
            if (showThreadsPopup_) { showThreadsPopup_ = false; return; }
            if (showSettings_) { showSettings_ = false; return; }
            if (searchFocused_ || !searchQuery_.empty()) {
                searchFocused_ = false;
                searchQuery_.clear();
                chat_.setSearchQuery("");
                composer_.setFocused(window_, true);
                return;
            }
            if (downloadingModel_.load(std::memory_order_acquire)) {
                cancelActiveDownload();
                inHub_ = true;
                showToast("Download cancelled");
                return;
            }
            if (engine_.state() == EngineState::Loading) {
                engine_.requestCancelLoad();
                inHub_ = true;
                showToast("Model load cancelled");
                return;
            }
            if (engine_.state() == EngineState::Generating) {
                engine_.requestStop();
            }
            return;
        }
        if (ctrl && ev.key.key == SDLK_C && chat_.hasSelection()) {
            SDL_SetClipboardText(chat_.selectedText().c_str());
            showToast("Copied selected text");
            return;
        }
    }

    // Search input handling when search box is focused
    if (searchFocused_ && !inHub_) {
        if (ev.type == SDL_EVENT_TEXT_INPUT && ev.text.text) {
            searchQuery_ += sanitizeDisplayText(ev.text.text);
            chat_.setSearchQuery(searchQuery_);
            return;
        }
        if (ev.type == SDL_EVENT_KEY_DOWN) {
            bool ctrl = (ev.key.mod & SDL_KMOD_CTRL) || (ev.key.mod & SDL_KMOD_GUI);
            if (ev.key.key == SDLK_BACKSPACE) {
                if (ctrl) searchQuery_.clear();
                else if (!searchQuery_.empty()) searchQuery_.erase(utf8Prev(searchQuery_, searchQuery_.size()));
                chat_.setSearchQuery(searchQuery_);
                return;
            }
            if (ev.key.key == SDLK_RETURN || ev.key.key == SDLK_KP_ENTER) {
                searchFocused_ = false;
                composer_.setFocused(window_, true);
                return;
            }
            if (ctrl && ev.key.key == SDLK_V) {
                char* clip = SDL_GetClipboardText();
                if (clip) {
                    searchQuery_ += sanitizeDisplayText(clip);
                    SDL_free(clip);
                    chat_.setSearchQuery(searchQuery_);
                }
                return;
            }
        }
    }

    // Hub mouse-wheel scrolling
    if (inHub_ && ev.type == SDL_EVENT_MOUSE_WHEEL) {
        hubScrollY_ -= ev.wheel.y * 42.0f * displayScale_;
        hubScrollY_ = std::clamp(hubScrollY_, 0.0f, hubMaxScroll_);
        return;
    }

    bool anyDropOpen = modelDropdown_.isOpen() || themeDropdown_.isOpen();
    if (!inHub_ && !downloadingModel_.load(std::memory_order_acquire) && engine_.state() != EngineState::Loading) {
        int chosenModel = modelDropdown_.handleEvent(ev, modelDropdownRect_, displayScale_);
        if (chosenModel >= 0) {
            loadSelectedModel();
            return;
        }
        int chosenTheme = themeDropdown_.handleEvent(ev, themeDropdownRect_, displayScale_);
        if (chosenTheme >= 0) {
            applyTheme(static_cast<ThemeId>(chosenTheme), settings_.accentIndex);
            return;
        }
        if (anyDropOpen && ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            return;
        }
    }

    if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) {
        float mx = ev.button.x, my = ev.button.y;

        if (downloadingModel_.load(std::memory_order_acquire) || engine_.state() == EngineState::Loading) {
            if (draw::pointInRect(mx, my, cancelLoadBtnRect_)) {
                if (downloadingModel_.load(std::memory_order_acquire)) {
                    cancelActiveDownload();
                    inHub_ = true;
                    showToast("Download cancelled");
                } else if (engine_.state() == EngineState::Loading) {
                    engine_.requestCancelLoad();
                    inHub_ = true;
                    showToast("Model load cancelled");
                }
            }
            return;
        }

        if (inHub_) {
            if (draw::pointInRect(mx, my, hubNewRoomBtnRect_)) {
                openRoomBuilder(-1);
                return;
            }
            if (draw::pointInRect(mx, my, hubHwBtnRect_)) {
                hwReport_ = engine_.queryHardwareReport();
                refreshFitPlan();
                showHwInspector_ = true;
                return;
            }
            for (const auto& hc : hubCardHits_) {
                if (hc.domainIdx < 0) {
                    if (draw::pointInRect(mx, my, hc.card)) {
                        openRoomBuilder(-1);
                        return;
                    }
                } else {
                    if (hc.editBtn.w > 0.0f && draw::pointInRect(mx, my, hc.editBtn)) {
                        openRoomBuilder(hc.domainIdx);
                        return;
                    }
                    if (hc.deleteBtn.w > 0.0f && draw::pointInRect(mx, my, hc.deleteBtn)) {
                        deleteCustomDomain(hc.domainIdx);
                        return;
                    }
                    if (draw::pointInRect(mx, my, hc.card)) {
                        selectDomain(hc.domainIdx);
                        return;
                    }
                }
            }
            return;
        }

        // Threads popup clicks
        if (showThreadsPopup_) {
            if (draw::pointInRect(mx, my, threadsPopupRect_)) {
                for (const auto& tr : threadRowHits_) {
                    if (tr.delRect.w > 0.0f && draw::pointInRect(mx, my, tr.delRect)) {
                        deleteThreadInActiveRoom(tr.threadIdx);
                        return;
                    }
                    if (draw::pointInRect(mx, my, tr.rowRect)) {
                        switchThreadInActiveRoom(tr.threadIdx);
                        return;
                    }
                }
                return;
            }
            showThreadsPopup_ = false;
        }

        if (draw::pointInRect(mx, my, hubBtnRect_)) {
            syncActiveChatToRoom();
            saveChatHistory();
            inHub_ = true;
            return;
        }
        if (draw::pointInRect(mx, my, loadBtnRect_)) {
            if (engine_.state() == EngineState::Ready) {
                engine_.unloadModelAsync();
                showToast("Model unloaded from memory");
            } else if (engine_.state() == EngineState::Loading) {
                engine_.requestCancelLoad();
                showToast("Model load cancelled");
            } else {
                loadSelectedModel();
            }
            return;
        }
        if (draw::pointInRect(mx, my, refreshBtnRect_)) {
            refreshModelList();
            showToast("Rescanned /models/ for GGUF files");
            return;
        }
        if (draw::pointInRect(mx, my, hwBtnRect_)) {
            hwReport_ = engine_.queryHardwareReport();
            refreshFitPlan();
            showHwInspector_ = true;
            return;
        }
        if (draw::pointInRect(mx, my, fileBtnRect_)) {
            openTextFileDialog();
            return;
        }
        if (draw::pointInRect(mx, my, exportBtnRect_)) {
            exportCurrentChat();
            return;
        }
        if (draw::pointInRect(mx, my, settingsBtnRect_)) {
            showSettings_ = !showSettings_;
            return;
        }
        if (draw::pointInRect(mx, my, promptBtnRect_)) {
            openRoomBuilder(activeDomainIdx_);
            return;
        }
        if (showSettings_) {
            float s = displayScale_;
            int w = 0, h = 0;
            SDL_GetWindowSizeInPixels(window_, &w, &h);
            float boxW = 520.0f * s, boxH = 340.0f * s;
            float bx = (w - boxW) * 0.5f, by = (h - boxH) * 0.5f;
            if (!draw::pointInRect(mx, my, {bx, by, boxW, boxH})) {
                showSettings_ = false;
                return;
            }
            float rowY = by + 56.0f * s;
            float btnSz = 28.0f * s;
            float minusX = bx + boxW - 120.0f * s;
            float plusX = bx + boxW - 44.0f * s;
            for (int row = 0; row < 4; ++row) {
                SDL_FRect mR{minusX, rowY + row * 64.0f * s, btnSz, btnSz};
                SDL_FRect pR{plusX, rowY + row * 64.0f * s, btnSz, btnSz};
                int delta = draw::pointInRect(mx, my, mR) ? -1 : (draw::pointInRect(mx, my, pR) ? 1 : 0);
                if (delta != 0) {
                    if (row == 0) settings_.temperature = std::clamp(settings_.temperature + delta * 0.05f, 0.0f, 1.5f);
                    else if (row == 1) settings_.maxTokens = std::clamp(settings_.maxTokens + delta * 256, 128, 4096);
                    else if (row == 2) settings_.contextSize = std::clamp(settings_.contextSize + delta * 512, 512, 8192);
                    else if (row == 3) {
                        settings_.threads = std::clamp(settings_.threads + delta, 1, 32);
                        engine_.updateThreads(settings_.threads);
                    }
                    settingsStore_.saveSettings(settings_);
                    return;
                }
            }
            return;
        }
        if (draw::pointInRect(mx, my, thinkBtnRect_)) {
            settings_.showThinking = !settings_.showThinking;
            settingsStore_.saveSettings(settings_);
            showToast(settings_.showThinking ? "Thinking output: ON" : "Thinking output: OFF");
            return;
        }
        if (draw::pointInRect(mx, my, clearBtnRect_)) {
            if (engine_.state() != EngineState::Generating) {
                chat_.clearMessages();
                saveChatHistory();
                showToast("Current chat session cleared");
            }
            return;
        }

        // Chat Room Toolbar buttons (Threads, + New, Save KV, Load KV, Search)
        if (draw::pointInRect(mx, my, threadsBtnRect_)) {
            showThreadsPopup_ = !showThreadsPopup_;
            return;
        }
        if (draw::pointInRect(mx, my, newThreadBtnRect_)) {
            createNewThreadInActiveRoom();
            return;
        }
        if (draw::pointInRect(mx, my, saveKvBtnRect_)) {
            saveActiveKvCheckpoint();
            return;
        }
        if (draw::pointInRect(mx, my, loadKvBtnRect_)) {
            restoreActiveKvCheckpoint();
            return;
        }
        if (!searchQuery_.empty() && draw::pointInRect(mx, my, searchClearBtnRect_)) {
            searchQuery_.clear();
            chat_.setSearchQuery("");
            searchFocused_ = false;
            return;
        }
        if (draw::pointInRect(mx, my, searchBoxRect_)) {
            searchFocused_ = true;
            composer_.setFocused(window_, false);
            SDL_StartTextInput(window_);
            return;
        } else if (searchFocused_) {
            searchFocused_ = false;
        }

        for (int i = 0; i < 6; ++i) {
            if (draw::pointInRect(mx, my, accentSwatches_[i])) {
                applyTheme(settings_.theme, i);
                return;
            }
        }
    }

    if (inHub_ || showSettings_) return;

    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window_, &w, &h);
    float winW = static_cast<float>(w), winH = static_cast<float>(h);
    bool compact = (winW < 920.0f * displayScale_);
    float pad = 16.0f * displayScale_;
    float topBarH = 62.0f * displayScale_;
    float toolbarH = 34.0f * displayScale_;
    float sidebarW = compact ? 0.0f : std::clamp(winW * 0.27f, 275.0f * displayScale_, 345.0f * displayScale_);
    float rightX = compact ? pad : (pad + sidebarW + pad);
    float rightW = winW - rightX - pad;
    float composerH = 114.0f * displayScale_;
    float rightTop = compact ? (topBarH + pad + 170.0f * displayScale_) : (topBarH + pad);
    float chatTop = rightTop + toolbarH + 8.0f * displayScale_;
    SDL_FRect chatRect{rightX, chatTop, rightW, std::max(140.0f, winH - chatTop - composerH - pad * 2.0f)};
    SDL_FRect compRect{rightX, chatRect.y + chatRect.h + pad * 0.7f, rightW, composerH};

    ChatAction cact = chat_.handleEvent(ev, chatRect, fonts_, displayScale_);
    if (cact.type == ChatAction::Type::CopyFullMessage ||
        cact.type == ChatAction::Type::CopyParagraph ||
        cact.type == ChatAction::Type::CopyCodeBlock ||
        cact.type == ChatAction::Type::CopySelection) {
        SDL_SetClipboardText(cact.payload.c_str());
        showToast(cact.type == ChatAction::Type::CopyCodeBlock ? "Copied code block"
                  : (cact.type == ChatAction::Type::CopySelection ? "Copied selected text"
                  : (cact.type == ChatAction::Type::CopyParagraph ? "Copied paragraph" : "Copied AI response")));
        return;
    } else if (cact.type == ChatAction::Type::RegenerateFromMessage) {
        regenerateFromMessage(cact.messageIndex);
        return;
    }

    if (!searchFocused_) {
        ComposerAction pact = composer_.handleEvent(ev, window_, compRect, fonts_,
                                                    engine_.state() == EngineState::Generating, displayScale_);
        const DomainIcon domIcon = domains_[static_cast<size_t>(activeDomainIdx_)].icon;
        switch (pact) {
            case ComposerAction::SendMessage: {
                std::string q = composer_.text();
                composer_.clear();
                sendUserQuestion(q);
                break;
            }
            case ComposerAction::StopGeneration:
                engine_.requestStop();
                break;
            case ComposerAction::QuickPromptPathophysiology:
                if (domIcon == DomainIcon::Math) composer_.setText("Prove step by step that ");
                else if (domIcon == DomainIcon::Physics) composer_.setText("Derive from first principles the equation for ");
                else if (domIcon == DomainIcon::MegaScience) composer_.setText("Summarize the experimental mechanism and key findings for ");
                else if (domIcon == DomainIcon::Code) composer_.setText("Review and improve the following code for bugs and edge cases:\n");
                else if (domIcon == DomainIcon::Neural) composer_.setText("Provide a deep, structured analysis of ");
                else composer_.setText("Explain the pathophysiology of ");
                break;
            case ComposerAction::QuickPromptSymptoms:
                if (domIcon == DomainIcon::Math) composer_.setText("Solve the following equation step by step and verify all roots: ");
                else if (domIcon == DomainIcon::Physics) composer_.setText("Explain the governing physical laws and boundary conditions for ");
                else if (domIcon == DomainIcon::MegaScience) composer_.setText("Explain the molecular and cellular mechanism of ");
                else if (domIcon == DomainIcon::Code) composer_.setText("Diagnose and fix the bug or memory issue in:\n");
                else if (domIcon == DomainIcon::Neural) composer_.setText("Summarize the core takeaways and key points of ");
                else composer_.setText("Explain the typical symptoms, red flags, and medical terminology for ");
                break;
            case ComposerAction::QuickPromptReport:
                if (domIcon == DomainIcon::Math) composer_.setText("Explain the geometric and algebraic intuition behind ");
                else if (domIcon == DomainIcon::Physics) composer_.setText("Perform a dimensional analysis and units verification for ");
                else if (domIcon == DomainIcon::MegaScience) composer_.setText("Compare and contrast the scientific principles of ");
                else if (domIcon == DomainIcon::Code) composer_.setText("Optimize the performance and time/space complexity of:\n");
                else if (domIcon == DomainIcon::Neural) composer_.setText("Explain step by step how to approach ");
                else composer_.setText("Create a structured educational medical overview (definition, etiology, mechanism, workup, and management principles) for ");
                break;
            case ComposerAction::QuickPromptMcq:
                if (domIcon == DomainIcon::Math) composer_.setText("Create a challenging mathematics practice problem with a full worked solution on ");
                else if (domIcon == DomainIcon::Physics) composer_.setText("Walk through a physics thought experiment illustrating ");
                else if (domIcon == DomainIcon::MegaScience) composer_.setText("Create structured scientific research study notes on ");
                else if (domIcon == DomainIcon::Code) composer_.setText("Design a clean modular architecture for ");
                else if (domIcon == DomainIcon::Neural) composer_.setText("Brainstorm practical approaches and trade-offs for ");
                else composer_.setText("Generate a medical multiple-choice practice question with 4 options and an educational explanation on ");
                break;
            default:
                break;
        }
    }
}

void App::update(float dt) {
    animTime_ += dt;
    if (toastTimer_ > 0.0f) toastTimer_ = std::max(0.0f, toastTimer_ - dt);

    if (downloadFinished_.exchange(false, std::memory_order_acq_rel)) {
        if (downloadThread_.joinable()) {
            downloadThread_.join();
        }
        if (downloadOk_) {
            refreshModelList();
            int idx = modelMgr_.findIndexByFilename(downloadTargetFilename_);
            if (idx >= 0) {
                modelDropdown_.setSelectedIndex(idx);
                loadSelectedModel();
            }
        } else if (!cancelDownload_.load(std::memory_order_acquire)) {
            showToast("Download failed (check internet / URL)");
        }
    }

    memPollTimer_ += dt;
    if (memPollTimer_ >= 0.75f) {
        memPollTimer_ = 0.0f;
        memSnap_ = querySystemMemory();
    }

    EnginePollUpdate up = engine_.poll();
    engineTelem_ = up.telemetry;
    if (up.loadFinished && up.state == EngineState::Ready) {
        inHub_ = false;
        refreshFitPlan();
    }

    // Dispatch queued file analysis prompt as soon as engine is Ready!
    if (engine_.state() == EngineState::Ready && !inHub_) {
        std::string filePrompt;
        {
            std::lock_guard<std::mutex> lock(fileMutex_);
            if (!pendingFilePrompt_.empty()) {
                filePrompt = std::move(pendingFilePrompt_);
                pendingFilePrompt_.clear();
            }
        }
        if (!filePrompt.empty()) {
            sendUserQuestion(filePrompt);
        }
    }

    tokenPulse_ = !up.newTokenChunk.empty();
    if (up.state == EngineState::Generating) {
        genElapsed_ += dt;
        if (tokenPulse_) {
            ++genChunks_;
            if (genElapsed_ > 0.1f) lastTokPerSec_ = genChunks_ / genElapsed_;
        }
    } else if (up.generationFinished) {
        if (up.telemetry.evalTps > 0.05) {
            lastTokPerSec_ = static_cast<float>(up.telemetry.evalTps);
        }
        genChunks_ = 0;
        genElapsed_ = 0.0f;
    }

    if (tokenPulse_) {
        chat_.appendTokenToLast(up.newTokenChunk);
    }
    if (up.generationFinished) {
        chat_.finishStreamingLast();
        saveChatHistory();
    }
    if (up.hasError && !up.errorMessage.empty()) {
        showToast(up.errorMessage);
    }

    DoctorState dState = DoctorState::Idle;
    switch (up.state) {
        case EngineState::Loading:    dState = DoctorState::Loading; break;
        case EngineState::Generating: dState = tokenPulse_ ? DoctorState::Responding : DoctorState::Thinking; break;
        case EngineState::Ready:      dState = DoctorState::Ready; break;
        case EngineState::Error:      dState = DoctorState::Error; break;
        default:                      dState = DoctorState::Idle; break;
    }
    doctor_.update(dt, dState, up.loadProgress, tokenPulse_);

    bool hoverHand = false;
    if (showRoomBuilder_) {
        hoverHand = draw::pointInRect(mouseX_, mouseY_, builderSaveBtn_) ||
                    draw::pointInRect(mouseX_, mouseY_, builderCancelBtn_) ||
                    draw::pointInRect(mouseX_, mouseY_, builderPickModelBtn_) ||
                    draw::pointInRect(mouseX_, mouseY_, builderBrowseGgufBtn_) ||
                    draw::pointInRect(mouseX_, mouseY_, builderPromptClearBtn_) ||
                    draw::pointInRect(mouseX_, mouseY_, builderPromptCopyBtn_) ||
                    draw::pointInRect(mouseX_, mouseY_, builderPromptPasteBtn_) ||
                    (builder_.editingDomainIdx >= 0 && draw::pointInRect(mouseX_, mouseY_, builderDeleteBtn_));
    } else if (downloadingModel_.load(std::memory_order_acquire) || up.state == EngineState::Loading) {
        hoverHand = draw::pointInRect(mouseX_, mouseY_, cancelLoadBtnRect_);
    } else if (inHub_) {
        hoverHand = draw::pointInRect(mouseX_, mouseY_, hubNewRoomBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, hubHwBtnRect_);
        for (const auto& hc : hubCardHits_) {
            if (draw::pointInRect(mouseX_, mouseY_, hc.card)) { hoverHand = true; break; }
        }
    } else {
        hoverHand = composer_.isHoveringInteractive(mouseX_, mouseY_) ||
                    chat_.isHoveringInteractive(mouseX_, mouseY_) ||
                    draw::pointInRect(mouseX_, mouseY_, hubBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, loadBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, refreshBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, hwBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, thinkBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, fileBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, exportBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, settingsBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, promptBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, clearBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, threadsBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, newThreadBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, saveKvBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, loadKvBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, modelDropdownRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, themeDropdownRect_);
    }
    SDL_SetCursor(hoverHand ? handCursor_ : arrowCursor_);
}

void App::render() {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window_, &w, &h);
    float winW = static_cast<float>(w);
    float winH = static_cast<float>(h);
    float s = displayScale_;

    draw::fillRect(renderer_, {0, 0, winW, winH}, theme_.bgPrimary);

    auto renderToastAndDrag = [&]() {
        if (dragHovering_) {
            SDL_FRect dz{10.0f * s, 10.0f * s, winW - 20.0f * s, winH - 20.0f * s};
            draw::fillRoundedRect(renderer_, dz, 18.0f * s, withAlpha(theme_.accent, 32));
            draw::strokeRoundedRect(renderer_, dz, 18.0f * s, 3.0f * s, theme_.accent);
            std::string dmsg = "Drop .gguf model to load, or drop any text/code file to analyze";
            float dw = 0.0f, dh = 0.0f;
            fonts_.measureText(FontRole::Heading, dmsg, dw, dh);
            SDL_FRect pill{(winW - dw - 36.0f * s) * 0.5f, (winH - dh - 20.0f * s) * 0.5f, dw + 36.0f * s, dh + 20.0f * s};
            draw::fillRoundedRect(renderer_, pill, 12.0f * s, theme_.bgSecondary);
            draw::strokeRoundedRect(renderer_, pill, 12.0f * s, 1.5f, theme_.accent);
            fonts_.drawText(FontRole::Heading, dmsg, pill.x + 18.0f * s, pill.y + 10.0f * s, theme_.textPrimary);
        }
        if (toastTimer_ > 0.0f && !toastText_.empty()) {
            float tw = 0.0f, th = 0.0f;
            fonts_.measureText(FontRole::Body, toastText_, tw, th);
            float boxW = std::min(winW - 40.0f, tw + 32.0f * s);
            float boxH = th + 16.0f * s;
            SDL_FRect toastRect{(winW - boxW) * 0.5f, 70.0f * s, boxW, boxH};
            draw::fillRoundedRect(renderer_, toastRect, 10.0f * s, theme_.bgCard);
            draw::strokeRoundedRect(renderer_, toastRect, 10.0f * s, 1.4f, theme_.accent);
            fonts_.drawText(FontRole::Body, toastText_, toastRect.x + 16.0f * s, toastRect.y + 8.0f * s, theme_.textPrimary);
        }
    };

    if (downloadingModel_.load(std::memory_order_acquire) || engine_.state() == EngineState::Loading) {
        bool isDl = downloadingModel_.load(std::memory_order_acquire);
        std::string title = isDl ? ("Downloading " + domains_[static_cast<size_t>(activeDomainIdx_)].title)
                                 : ("Loading " + domains_[static_cast<size_t>(activeDomainIdx_)].title);
        std::string sub;
        if (isDl) {
            uint64_t dlBytes = downloadedBytes_.load(std::memory_order_acquire);
            sub = "Fetching " + downloadTargetFilename_ + " (" + formatBytes(dlBytes) + " downloaded)...";
        } else {
            sub = "Mapping " + domains_[static_cast<size_t>(activeDomainIdx_)].modelFilename + " into memory...";
        }
        auto pollUp = engine_.poll();
        renderFullScreenLoading(winW, winH, isDl ? 0.0f : pollUp.loadProgress, title, sub);
        renderToastAndDrag();
        SDL_RenderPresent(renderer_);
        return;
    }

    if (inHub_) {
        renderDomainHub(winW, winH);
        if (showHwInspector_) renderHwInspectorOverlay(winW, winH);
        if (showRoomBuilder_) renderRoomBuilderOverlay(winW, winH);
        renderToastAndDrag();
        SDL_RenderPresent(renderer_);
        return;
    }

    const float pad = 16.0f * s;
    const float topBarH = 62.0f * s;

    // 1. Top Navigation & Model Bar
    SDL_FRect topBar{0, 0, winW, topBarH};
    draw::fillRect(renderer_, topBar, theme_.bgSecondary);
    draw::fillRect(renderer_, {0, topBarH - 1.0f, winW, 1.0f}, theme_.border);

    EngineState st = engine_.state();
    bool modelActive = (st == EngineState::Ready || st == EngineState::Generating);
    bool onGpu = modelActive && (engineTelem_.gpuLayersOffloaded > 0);
    SDL_Color fluoGpu{0, 255, 163, 255};
    SDL_Color fluoRam{255, 184, 0, 255};
    SDL_Color ledCol = !modelActive ? theme_.textMuted : (onGpu ? fluoGpu : fluoRam);

    fonts_.drawText(FontRole::Title, "MedAI", pad, 10.0f * s, theme_.textPrimary);
    SDL_FRect badge{pad + 86.0f * s, 15.0f * s, 86.0f * s, 22.0f * s};
    draw::fillRoundedRect(renderer_, badge, 6.0f * s,
                          modelActive ? withAlpha(ledCol, 34) : theme_.accentSoft);
    if (modelActive) {
        draw::strokeRoundedRect(renderer_, badge, 6.0f * s, 1.0f, withAlpha(ledCol, 150));
        float lx = badge.x + 11.0f * s;
        float ly = badge.y + badge.h * 0.5f;
        draw::fillCircle(renderer_, lx, ly, 6.0f * s, withAlpha(ledCol, 70), 14);
        draw::fillCircle(renderer_, lx, ly, 3.6f * s, ledCol, 14);
        fonts_.drawText(FontRole::Small, onGpu ? "GPU" : "RAM",
                        badge.x + 22.0f * s, badge.y + 4.0f * s, ledCol);
    } else {
        fonts_.drawText(FontRole::Small, "LOCAL AI", badge.x + 11.0f * s, badge.y + 4.0f * s, theme_.accent);
    }

    hubBtnRect_ = {badge.x + badge.w + 10.0f * s, (topBarH - 30.0f * s) * 0.5f, 64.0f * s, 30.0f * s};
    bool hovHub = draw::pointInRect(mouseX_, mouseY_, hubBtnRect_);
    draw::fillRoundedRect(renderer_, hubBtnRect_, 8.0f * s, hovHub ? theme_.bgHover : theme_.bgCard);
    draw::strokeRoundedRect(renderer_, hubBtnRect_, 8.0f * s, 1.0f, theme_.border);
    fonts_.drawText(FontRole::Small, "AI Hub", hubBtnRect_.x + 11.0f * s, hubBtnRect_.y + 8.0f * s, theme_.textSecondary);

    float rightEdge = winW - pad;
    float ctrlH = 34.0f * s;
    float ctrlY = (topBarH - ctrlH) * 0.5f;

    auto placeBtn = [&](SDL_FRect& outR, float wBtn) {
        outR = {rightEdge - wBtn, ctrlY, wBtn, ctrlH};
        rightEdge -= wBtn + 6.0f * s;
    };

    placeBtn(clearBtnRect_,    54.0f * s);
    placeBtn(settingsBtnRect_, 44.0f * s);
    placeBtn(promptBtnRect_, 58.0f * s);
    placeBtn(hwBtnRect_,       42.0f * s);
    placeBtn(exportBtnRect_,   48.0f * s);
    placeBtn(fileBtnRect_,     48.0f * s);
    placeBtn(thinkBtnRect_,    78.0f * s);
    placeBtn(themeDropdownRect_, 132.0f * s);
    placeBtn(refreshBtnRect_,  56.0f * s);
    placeBtn(loadBtnRect_,     76.0f * s);

    float modelW = std::clamp(rightEdge - (hubBtnRect_.x + hubBtnRect_.w + 10.0f * s), 120.0f * s, 250.0f * s);
    modelDropdownRect_ = {rightEdge - modelW, ctrlY, modelW, ctrlH};

    modelDropdown_.renderAnchor(renderer_, modelDropdownRect_, "Select GGUF Model...", theme_, fonts_, s);
    themeDropdown_.renderAnchor(renderer_, themeDropdownRect_, "Theme", theme_, fonts_, s);

    bool loadedOrLoading = (st == EngineState::Ready || st == EngineState::Loading);
    draw::fillRoundedRect(renderer_, loadBtnRect_, 10.0f * s,
                          loadedOrLoading ? theme_.bgCard : theme_.accent);
    if (loadedOrLoading) draw::strokeRoundedRect(renderer_, loadBtnRect_, 10.0f * s, 1.0f, theme_.borderStrong);
    const char* loadTxt = downloadingModel_.load(std::memory_order_acquire) ? "Downloading..."
                        : (modelMgr_.models().empty() ? "Download"
                        : ((st == EngineState::Ready) ? "Unload"
                        : (st == EngineState::Loading ? "Cancel" : "Load")));
    float ltw = 0.0f, lth = 0.0f;
    fonts_.measureText(FontRole::BodyBold, loadTxt, ltw, lth);
    fonts_.drawText(FontRole::BodyBold, loadTxt,
                    loadBtnRect_.x + (loadBtnRect_.w - ltw) * 0.5f,
                    loadBtnRect_.y + (loadBtnRect_.h - lth) * 0.5f,
                    loadedOrLoading ? theme_.textPrimary : theme_.textOnAccent);

    auto drawSubBtn = [&](const SDL_FRect& r, const char* txt, bool activeHighlight = false) {
        bool hov = draw::pointInRect(mouseX_, mouseY_, r);
        draw::fillRoundedRect(renderer_, r, 10.0f * s, activeHighlight ? theme_.accentSoft : (hov ? theme_.bgHover : theme_.bgCard));
        draw::strokeRoundedRect(renderer_, r, 10.0f * s, 1.0f, activeHighlight ? theme_.accent : theme_.border);
        float tw = 0.0f, th = 0.0f;
        fonts_.measureText(FontRole::Small, txt, tw, th);
        fonts_.drawText(FontRole::Small, txt, r.x + (r.w - tw) * 0.5f, r.y + (r.h - th) * 0.5f,
                        activeHighlight ? theme_.accent : theme_.textSecondary);
    };
    drawSubBtn(refreshBtnRect_,  "Scan");
    drawSubBtn(thinkBtnRect_,    settings_.showThinking ? "Think: ON" : "Think: OFF", settings_.showThinking);
    drawSubBtn(fileBtnRect_,     "File");
    drawSubBtn(exportBtnRect_,   "Exp");
    drawSubBtn(hwBtnRect_,       "Hw");
    drawSubBtn(settingsBtnRect_, "Cfg");
    drawSubBtn(promptBtnRect_, "Prompt");
    drawSubBtn(clearBtnRect_,    "Clear");

    // 2. Responsive Main Split (Sidebar Specialist + Telemetry | Toolbar + Chat + Composer)
    bool compact = (winW < 920.0f * s);
    float sidebarW = compact ? (winW - pad * 2.0f) : std::clamp(winW * 0.27f, 275.0f * s, 345.0f * s);
    const auto& activeDom = domains_[static_cast<size_t>(activeDomainIdx_)];

    if (!compact) {
        float docH = std::clamp((winH - topBarH - pad * 3.0f) * 0.54f, 230.0f * s, 370.0f * s);
        SDL_FRect docRect{pad, topBarH + pad, sidebarW, docH};
        doctor_.render(renderer_, docRect, theme_, fonts_, s, activeDom.icon, activeDom.title);

        SDL_FRect infoRect{pad, docRect.y + docRect.h + pad, sidebarW,
                           std::max(140.0f, winH - (docRect.y + docRect.h + pad * 2.0f))};
        draw::fillRoundedRect(renderer_, infoRect, 16.0f * s, theme_.bgSecondary);
        draw::strokeRoundedRect(renderer_, infoRect, 16.0f * s, 1.0f, theme_.border);

        float ix = infoRect.x + 14.0f * s;
        float iy = infoRect.y + 14.0f * s;
        fonts_.drawText(FontRole::Small, "LOCAL INFERENCE & SYSTEM", ix, iy, theme_.accent);
        if (modelActive) {
            std::string modeTxt = onGpu
                ? ("GPU (" + std::to_string(engineTelem_.gpuLayersOffloaded) + "L)")
                : "RAM / CPU";
            float mtw = 0.0f, mth = 0.0f;
            fonts_.measureText(FontRole::Small, modeTxt, mtw, mth);
            float pillW = mtw + 24.0f * s;
            float pillH = 20.0f * s;
            SDL_FRect ledPill{infoRect.x + infoRect.w - 14.0f * s - pillW, iy - 2.0f * s, pillW, pillH};
            draw::fillRoundedRect(renderer_, ledPill, 6.0f * s, withAlpha(ledCol, 32));
            draw::strokeRoundedRect(renderer_, ledPill, 6.0f * s, 1.0f, withAlpha(ledCol, 150));
            float lx = ledPill.x + 10.0f * s;
            float ly = ledPill.y + pillH * 0.5f;
            draw::fillCircle(renderer_, lx, ly, 5.5f * s, withAlpha(ledCol, 75), 14);
            draw::fillCircle(renderer_, lx, ly, 3.3f * s, ledCol, 14);
            fonts_.drawText(FontRole::Small, modeTxt, ledPill.x + 18.0f * s, ledPill.y + (pillH - mth) * 0.5f, ledCol);
        }
        iy += 20.0f * s;

        auto meta = engine_.loadedMetadata();
        std::string mdlLine = meta.modelName.empty() ? "Model: None loaded" : ("Model: " + meta.modelName);
        fonts_.drawText(FontRole::BodyBold, mdlLine, ix, iy, theme_.textPrimary);
        iy += 21.0f * s;

        std::string ramLine = "Process RAM: " + formatBytes(memSnap_.processRssBytes) +
                              " / " + formatBytes(memSnap_.systemTotalBytes);
        fonts_.drawText(FontRole::Small, ramLine, ix, iy, theme_.textSecondary);
        iy += 17.0f * s;

        std::string cpuLine = "CPU SIMD: " + hwReport_.cpuIsa + " (" + std::to_string(hwReport_.physicalCores) + " cores)";
        fonts_.drawText(FontRole::Small, cpuLine, ix, iy, theme_.textMuted);
        iy += 17.0f * s;

        if (meta.valid) {
            std::string archLine = "GGUF v" + std::to_string(meta.version) + " · " + meta.architecture +
                                   " · " + meta.quantizationLabel + " (" + formatBytes(meta.fileSizeBytes) + ")";
            fonts_.drawText(FontRole::Small, archLine, ix, iy, theme_.textMuted);
            iy += 17.0f * s;
        }
        fonts_.drawText(FontRole::Small, "Engine: " + engine_.backendName(), ix, iy, theme_.textMuted);
        iy += 17.0f * s;

        if (engineTelem_.kvTokensCapacity > 0) {
            char kvBuf[64];
            std::snprintf(kvBuf, sizeof(kvBuf), "KV Cache: %u / %u tokens",
                          engineTelem_.kvTokensUsed, engineTelem_.kvTokensCapacity);
            fonts_.drawText(FontRole::Small, kvBuf, ix, iy, theme_.textMuted);
            iy += 17.0f * s;
        }

        if (lastTokPerSec_ > 0.1f) {
            char spdBuf[48];
            std::snprintf(spdBuf, sizeof(spdBuf), "Speed: %.1f tok/s", lastTokPerSec_);
            fonts_.drawText(FontRole::Small, spdBuf, ix, iy, theme_.accent);
            iy += 17.0f * s;
        }
        iy += 5.0f * s;

        fonts_.drawText(FontRole::Small, "ACCENT COLOR", ix, iy, theme_.textMuted);
        iy += 17.0f * s;
        const auto& presets = getAccentPresets();
        float swSize = 22.0f * s;
        for (int i = 0; i < 6; ++i) {
            accentSwatches_[i] = {ix + i * (swSize + 8.0f * s), iy, swSize, swSize};
            draw::fillCircle(renderer_, accentSwatches_[i].x + swSize * 0.5f,
                             accentSwatches_[i].y + swSize * 0.5f, swSize * 0.45f, presets[i].primary, 20);
            if (settings_.accentIndex == i) {
                draw::strokeCircle(renderer_, accentSwatches_[i].x + swSize * 0.5f,
                                   accentSwatches_[i].y + swSize * 0.5f, swSize * 0.54f, 2.0f, theme_.textPrimary, 24);
            }
        }
        iy += swSize + 10.0f * s;

        if (activeDom.icon == DomainIcon::Medical && iy + 32.0f * s < infoRect.y + infoRect.h) {
            fonts_.drawText(FontRole::Small, "Medical Disclaimer: Educational tool only.", ix, iy, theme_.textMuted);
            fonts_.drawText(FontRole::Small, "Not a substitute for clinical diagnosis.", ix, iy + 15.0f * s, theme_.textMuted);
        }
    } else {
        SDL_FRect docRect{pad, topBarH + pad, winW - pad * 2.0f, 155.0f * s};
        doctor_.render(renderer_, docRect, theme_, fonts_, s, activeDom.icon, activeDom.title);
    }

    // 3. Chat Room Toolbar (Multi-Chat Threads + KV Checkpoints + Live Ctrl+F Search)
    float rightX = compact ? pad : (pad + sidebarW + pad);
    float rightW = winW - rightX - pad;
    float toolbarH = 34.0f * s;
    float rightTop = compact ? (topBarH + pad + 170.0f * s) : (topBarH + pad);

    const auto& rw = rooms_[static_cast<size_t>(activeDomainIdx_)];
    const auto& activeThread = rw.threads[static_cast<size_t>(std::clamp(rw.activeThreadIdx, 0, static_cast<int>(rw.threads.size()) - 1))];
    std::string threadsLbl = "Chats (" + std::to_string(rw.threads.size()) + "): " +
                             activeThread.title.substr(0, std::min<size_t>(18, activeThread.title.size())) + " v";

    float tx = rightX;
    float tBtnW = std::min(210.0f * s, rightW * 0.30f);
    threadsBtnRect_   = {tx, rightTop, tBtnW, toolbarH};
    tx += tBtnW + 6.0f * s;
    newThreadBtnRect_ = {tx, rightTop, 74.0f * s, toolbarH};
    tx += 80.0f * s;
    saveKvBtnRect_    = {tx, rightTop, 68.0f * s, toolbarH};
    tx += 74.0f * s;
    loadKvBtnRect_    = {tx, rightTop, 72.0f * s, toolbarH};
    tx += 80.0f * s;

    drawSubBtn(threadsBtnRect_, threadsLbl.c_str(), showThreadsPopup_);
    drawSubBtn(newThreadBtnRect_, "+ New");
    drawSubBtn(saveKvBtnRect_, "Save KV");
    bool hasKv = settingsStore_.hasKvCheckpoint(activeDom.id, activeThread.id);
    drawSubBtn(loadKvBtnRect_, "Load KV", hasKv);
    if (hasKv) {
        draw::fillCircle(renderer_, loadKvBtnRect_.x + loadKvBtnRect_.w - 8.0f * s,
                         loadKvBtnRect_.y + 8.0f * s, 3.2f * s, theme_.statusOk, 12);
    }

    float searchW = std::max(120.0f * s, rightX + rightW - tx);
    searchBoxRect_ = {tx, rightTop, searchW, toolbarH};
    draw::fillRoundedRect(renderer_, searchBoxRect_, 10.0f * s, theme_.bgInput);
    draw::strokeRoundedRect(renderer_, searchBoxRect_, 10.0f * s, searchFocused_ ? 1.5f : 1.0f,
                            searchFocused_ ? theme_.accent : theme_.border);

    if (searchQuery_.empty()) {
        fonts_.drawText(FontRole::Small, searchFocused_ ? "Type to filter messages..." : "Search room (Ctrl+F)...",
                        searchBoxRect_.x + 10.0f * s, searchBoxRect_.y + 9.0f * s, theme_.textMuted);
        searchClearBtnRect_ = {};
    } else {
        std::string qDisp = searchQuery_ + " (" + std::to_string(chat_.visibleMatchCount()) + ")";
        fonts_.drawText(FontRole::Small, qDisp, searchBoxRect_.x + 10.0f * s, searchBoxRect_.y + 9.0f * s, theme_.textPrimary);
        searchClearBtnRect_ = {searchBoxRect_.x + searchBoxRect_.w - 26.0f * s, searchBoxRect_.y + 6.0f * s, 20.0f * s, 22.0f * s};
        draw::fillRoundedRect(renderer_, searchClearBtnRect_, 5.0f * s, theme_.bgCard);
        fonts_.drawText(FontRole::Small, "x", searchClearBtnRect_.x + 6.0f * s, searchClearBtnRect_.y + 3.0f * s, theme_.textSecondary);
    }

    // 4. Chat Viewport & Multiline Composer
    float composerH = 114.0f * s;
    float chatTop = rightTop + toolbarH + 8.0f * s;
    SDL_FRect chatRect{rightX, chatTop, rightW, std::max(140.0f, winH - chatTop - composerH - pad * 2.0f)};
    SDL_FRect compRect{rightX, chatRect.y + chatRect.h + pad * 0.7f, rightW, composerH};

    chat_.render(renderer_, chatRect, theme_, fonts_, s);
    composer_.render(renderer_, compRect, theme_, fonts_,
                     st == EngineState::Generating, st == EngineState::Ready, s);

    // 5. Overlays (Threads popup, Dropdowns, Settings, Hardware Inspector, Room Builder)
    if (showThreadsPopup_) {
        renderThreadsPopup(s);
    }
    modelDropdown_.renderMenuOverlay(renderer_, modelDropdownRect_, theme_, fonts_, s);
    themeDropdown_.renderMenuOverlay(renderer_, themeDropdownRect_, theme_, fonts_, s);

    if (showSettings_)    renderSettingsOverlay(winW, winH);
    if (showHwInspector_) renderHwInspectorOverlay(winW, winH);
    if (showRoomBuilder_) renderRoomBuilderOverlay(winW, winH);

    renderToastAndDrag();
    SDL_RenderPresent(renderer_);
}

void App::renderThreadsPopup(float s) {
    const auto& rw = rooms_[static_cast<size_t>(activeDomainIdx_)];
    int count = std::min<int>(static_cast<int>(rw.threads.size()), 8);
    float rowH = 34.0f * s;
    threadsPopupRect_ = {threadsBtnRect_.x, threadsBtnRect_.y + threadsBtnRect_.h + 4.0f * s,
                         std::max(250.0f * s, threadsBtnRect_.w), count * rowH + 10.0f * s};
    draw::fillRoundedRect(renderer_, threadsPopupRect_, 12.0f * s, theme_.bgSecondary);
    draw::strokeRoundedRect(renderer_, threadsPopupRect_, 12.0f * s, 1.4f, theme_.accent);

    threadRowHits_.clear();
    for (int i = 0; i < count; ++i) {
        const auto& th = rw.threads[static_cast<size_t>(i)];
        SDL_FRect rr{threadsPopupRect_.x + 5.0f * s, threadsPopupRect_.y + 5.0f * s + i * rowH,
                     threadsPopupRect_.w - 10.0f * s, rowH - 2.0f * s};
        bool hov = draw::pointInRect(mouseX_, mouseY_, rr);
        bool act = (i == rw.activeThreadIdx);
        if (hov || act) {
            draw::fillRoundedRect(renderer_, rr, 7.0f * s, hov ? theme_.bgHover : theme_.accentSoft);
        }
        std::string lbl = th.title + " (" + std::to_string(th.messages.size()) + ")";
        fonts_.drawText(FontRole::Small, lbl, rr.x + 10.0f * s, rr.y + 8.0f * s,
                        act ? theme_.accent : theme_.textPrimary);

        SDL_FRect delR{};
        if (rw.threads.size() > 1) {
            delR = {rr.x + rr.w - 26.0f * s, rr.y + 6.0f * s, 20.0f * s, 20.0f * s};
            bool dHov = draw::pointInRect(mouseX_, mouseY_, delR);
            draw::fillRoundedRect(renderer_, delR, 5.0f * s, dHov ? theme_.statusErr : theme_.bgCard);
            fonts_.drawText(FontRole::Small, "x", delR.x + 6.0f * s, delR.y + 2.0f * s,
                            dHov ? theme_.textOnAccent : theme_.textMuted);
        }
        threadRowHits_.push_back({i, rr, delR});
    }
}

void App::renderDomainHub(float winW, float winH) {
    float s = displayScale_;
    float pad = 28.0f * s;

    std::string title = "Choose Your Local AI Specialist";
    float tw = 0.0f, th = 0.0f;
    fonts_.measureText(FontRole::Title, title, tw, th);
    fonts_.drawText(FontRole::Title, title, (winW - tw) * 0.5f, 22.0f * s, theme_.textPrimary);

    std::string sub = "Select a room to auto-load its GGUF model, drag & drop a file, or build your own Custom AI Room";
    float sw = 0.0f, sh = 0.0f;
    fonts_.measureText(FontRole::Body, sub, sw, sh);
    fonts_.drawText(FontRole::Body, sub, (winW - sw) * 0.5f, 22.0f * s + th + 6.0f * s, theme_.textSecondary);

    // Top-right Hub utility buttons (+ New AI Room & Hw Fit)
    hubNewRoomBtnRect_ = {winW - pad - 142.0f * s, 24.0f * s, 142.0f * s, 34.0f * s};
    bool hovNew = draw::pointInRect(mouseX_, mouseY_, hubNewRoomBtnRect_);
    draw::fillRoundedRect(renderer_, hubNewRoomBtnRect_, 10.0f * s,
                          hovNew ? lerpColor(theme_.accent, SDL_Color{255, 255, 255, 255}, 0.14f) : theme_.accent);
    fonts_.drawText(FontRole::BodyBold, "+ New AI Room", hubNewRoomBtnRect_.x + 14.0f * s, hubNewRoomBtnRect_.y + 7.0f * s, theme_.textOnAccent);

    hubHwBtnRect_ = {hubNewRoomBtnRect_.x - 86.0f * s, 24.0f * s, 78.0f * s, 34.0f * s};
    bool hovHw = draw::pointInRect(mouseX_, mouseY_, hubHwBtnRect_);
    draw::fillRoundedRect(renderer_, hubHwBtnRect_, 10.0f * s, hovHw ? theme_.bgHover : theme_.bgCard);
    draw::strokeRoundedRect(renderer_, hubHwBtnRect_, 10.0f * s, 1.0f, theme_.border);
    fonts_.drawText(FontRole::Small, "Hw & Fit", hubHwBtnRect_.x + 13.0f * s, hubHwBtnRect_.y + 9.0f * s, theme_.textSecondary);

    float gridTop = 22.0f * s + th + sh + 24.0f * s;
    float gridBottom = winH - 42.0f * s;
    float viewportH = std::max(240.0f * s, gridBottom - gridTop);
    float gridW = std::min(winW - pad * 2.0f, 1100.0f * s);
    float gridX = (winW - gridW) * 0.5f;

    float gap = 18.0f * s;
    float cardW = (gridW - gap) * 0.5f;
    float cardH = std::clamp((viewportH - gap) * 0.5f, 175.0f * s, 255.0f * s);

    const size_t totalSlots = domains_.size() + 1; // +1 for "+ New Specialist" Builder Card
    const int totalRows = static_cast<int>((totalSlots + 1) / 2);
    const float contentH = totalRows * cardH + std::max(0, totalRows - 1) * gap;
    hubMaxScroll_ = std::max(0.0f, contentH - viewportH);
    hubScrollY_ = std::clamp(hubScrollY_, 0.0f, hubMaxScroll_);

    SDL_Rect hubClip{
        static_cast<int>(gridX - 4.0f * s),
        static_cast<int>(gridTop - 2.0f * s),
        std::max(1, static_cast<int>(gridW + 8.0f * s)),
        std::max(1, static_cast<int>(viewportH + 4.0f * s))
    };
    SDL_SetRenderClipRect(renderer_, &hubClip);

    hubCardHits_.clear();
    hubCardHits_.reserve(totalSlots);

    for (size_t i = 0; i < totalSlots; ++i) {
        int col = static_cast<int>(i % 2);
        int row = static_cast<int>(i / 2);
        SDL_FRect card{
            gridX + col * (cardW + gap),
            gridTop + row * (cardH + gap) - hubScrollY_,
            cardW,
            cardH
        };

        if (card.y + card.h < gridTop || card.y > gridBottom) continue;

        if (i == domains_.size()) {
            // "+ Create Custom AI Specialist" Builder Card
            bool hover = draw::pointInRect(mouseX_, mouseY_, card);
            draw::fillRoundedRect(renderer_, card, 18.0f * s, hover ? theme_.bgHover : withAlpha(theme_.bgCard, 175));
            draw::strokeRoundedRect(renderer_, card, 18.0f * s, hover ? 2.0f : 1.2f,
                                    hover ? theme_.accent : theme_.borderStrong);

            float cx = card.x + card.w * 0.5f;
            float cy = card.y + card.h * 0.42f;
            draw::fillCircle(renderer_, cx, cy, 24.0f * s, theme_.accentSoft, 28);
            draw::strokeCircle(renderer_, cx, cy, 24.0f * s, 1.6f * s, theme_.accent, 28);
            draw::fillRoundedRect(renderer_, {cx - 10.0f * s, cy - 2.0f * s, 20.0f * s, 4.0f * s}, 2.0f * s, theme_.accent);
            draw::fillRoundedRect(renderer_, {cx - 2.0f * s, cy - 10.0f * s, 4.0f * s, 20.0f * s}, 2.0f * s, theme_.accent);

            std::string bTitle = "+ Custom AI Room Builder";
            float btw = 0.0f, bth = 0.0f;
            fonts_.measureText(FontRole::Heading, bTitle, btw, bth);
            fonts_.drawText(FontRole::Heading, bTitle, cx - btw * 0.5f, cy + 32.0f * s, theme_.textPrimary);

            std::string bSub = "Create a custom specialist with any GGUF model, URL, prompt & theme";
            float bsw = 0.0f, bsh = 0.0f;
            fonts_.measureText(FontRole::Small, bSub, bsw, bsh);
            fonts_.drawText(FontRole::Small, bSub, cx - bsw * 0.5f, cy + 58.0f * s, theme_.textSecondary);

            hubCardHits_.push_back({-1, card, {}, {}});
            continue;
        }

        const auto& dom = domains_[i];
        bool hover = draw::pointInRect(mouseX_, mouseY_, card);
        SDL_Color cardBg = hover ? lerpColor(theme_.bgCard, dom.accent, 0.10f) : theme_.bgCard;
        SDL_Color cardBr = hover ? dom.accent : theme_.border;
        draw::fillRoundedRect(renderer_, card, 18.0f * s, cardBg);
        draw::strokeRoundedRect(renderer_, card, 18.0f * s, hover ? 2.0f : 1.0f, cardBr);

        draw::fillRoundedRect(renderer_, {card.x + 18.0f * s, card.y + 14.0f * s, 44.0f * s, 4.0f * s}, 2.0f * s, dom.accent);

        float ix = card.x + card.w - 46.0f * s;
        float iy = card.y + 42.0f * s;
        drawDomainVectorIcon(renderer_, dom.icon, ix, iy, s, dom.accent);

        SDL_FRect editR{}, delR{};
        if (dom.isCustom) {
            delR = {card.x + card.w - 38.0f * s, card.y + card.h - 34.0f * s, 24.0f * s, 22.0f * s};
            editR = {delR.x - 48.0f * s, delR.y, 44.0f * s, 22.0f * s};
        } else {
            editR = {card.x + card.w - 58.0f * s, card.y + card.h - 34.0f * s, 44.0f * s, 22.0f * s};
        }
        bool eHov = draw::pointInRect(mouseX_, mouseY_, editR);
        draw::fillRoundedRect(renderer_, editR, 6.0f * s, eHov ? theme_.bgHover : theme_.bgSecondary);
        draw::strokeRoundedRect(renderer_, editR, 6.0f * s, 1.0f, theme_.border);
        fonts_.drawText(FontRole::Small, "Edit", editR.x + 9.0f * s, editR.y + 3.0f * s, theme_.textSecondary);

        if (dom.isCustom) {
            bool dHov = draw::pointInRect(mouseX_, mouseY_, delR);
            draw::fillRoundedRect(renderer_, delR, 6.0f * s, dHov ? theme_.statusErr : theme_.bgSecondary);
            draw::strokeRoundedRect(renderer_, delR, 6.0f * s, 1.0f, theme_.border);
            fonts_.drawText(FontRole::Small, "x", delR.x + 8.0f * s, delR.y + 3.0f * s,
                            dHov ? theme_.textOnAccent : theme_.textMuted);
        }

        fonts_.drawText(FontRole::Small, dom.badge, card.x + 18.0f * s, card.y + 26.0f * s, dom.accent);
        fonts_.drawText(FontRole::Heading, dom.title, card.x + 18.0f * s, card.y + 46.0f * s, theme_.textPrimary);

        auto descLines = fonts_.wrapText(FontRole::Body, dom.description, card.w - 82.0f * s);
        float dy = card.y + 76.0f * s;
        float lh = fonts_.lineHeight(FontRole::Body);
        for (size_t ln = 0; ln < descLines.size() && ln < 3; ++ln) {
            fonts_.drawText(FontRole::Body, descLines[ln].text, card.x + 18.0f * s, dy, theme_.textSecondary);
            dy += lh;
        }

        int mIdx = modelMgr_.findIndexByFilename(dom.modelFilename);
        std::error_code ec;
        bool directExists = (mIdx < 0) && std::filesystem::exists(pathFromUtf8(dom.modelFilename), ec);
        bool found = (mIdx >= 0) || directExists;
        std::string resolvedPath = (mIdx >= 0) ? modelMgr_.models()[static_cast<size_t>(mIdx)].fullPath : dom.modelFilename;
        bool resident = found && engine_.isSameModelLoaded(resolvedPath);
        std::string shortModel = pathToUtf8(pathFromUtf8(dom.modelFilename).filename());
        std::string statusLbl = resident ? ("Resident in RAM · Instant Open (" + shortModel + ")")
                                         : (found ? ("Ready: " + shortModel)
                                                  : (dom.downloadUrl.empty() ? ("Missing in /models/: " + shortModel)
                                                                             : ("Click to Download: " + shortModel)));
        SDL_Color stCol = resident ? dom.accent : (found ? theme_.statusOk : (dom.downloadUrl.empty() ? theme_.statusWarn : dom.accent));
        draw::fillCircle(renderer_, card.x + 24.0f * s, card.y + card.h - 23.0f * s, 4.5f * s, stCol, 14);
        fonts_.drawText(FontRole::Small, statusLbl, card.x + 36.0f * s, card.y + card.h - 30.0f * s, theme_.textMuted);

        hubCardHits_.push_back({static_cast<int>(i), card, editR, delR});
    }

    SDL_SetRenderClipRect(renderer_, nullptr);

    std::string foot = std::string("MedAI ") + kAppVersion + " · Final Edition · Drag & drop any .gguf or text/code file onto this window";
    float fw = 0.0f, fh = 0.0f;
    fonts_.measureText(FontRole::Small, foot, fw, fh);
    fonts_.drawText(FontRole::Small, foot, (winW - fw) * 0.5f, winH - 28.0f * s, theme_.textMuted);
}

void App::renderRoomBuilderOverlay(float winW, float winH) {
    float s = displayScale_;
    draw::fillRect(renderer_, {0, 0, winW, winH}, SDL_Color{0, 0, 0, 150});

    float boxW = std::min(winW - 40.0f * s, 760.0f * s);
    float boxH = std::min(winH - 36.0f * s, 740.0f * s);
    float bx = (winW - boxW) * 0.5f;
    float by = (winH - boxH) * 0.5f;
    builderBoxRect_ = {bx, by, boxW, boxH};

    const auto& presets = getAccentPresets();
    SDL_Color acc = presets[std::clamp(builder_.accentIdx, 0, 5)].primary;

    draw::fillRoundedRect(renderer_, builderBoxRect_, 18.0f * s, theme_.bgSecondary);
    draw::strokeRoundedRect(renderer_, builderBoxRect_, 18.0f * s, 1.8f, acc);

    std::string hdr = (builder_.editingDomainIdx >= 0)
        ? "Edit Custom AI Specialist Room"
        : "Custom AI Room Builder — Create New Specialist";
    fonts_.drawText(FontRole::Heading, hdr, bx + 22.0f * s, by + 16.0f * s, theme_.textPrimary);
    fonts_.drawText(FontRole::Small, "Click any field or press Tab to edit · Right-click or Ctrl+V to paste · Saved in config/custom_domains.json",
                    bx + 22.0f * s, by + 42.0f * s, theme_.textMuted);

    const char* fieldLabels[6] = {
        "1. Room Title *",
        "2. Badge / Subtitle",
        "3. Card Description",
        "4. GGUF Model Filename or Path *",
        "5. HuggingFace Direct .gguf Download URL (optional — auto-downloads if missing)",
        "6. Custom System Prompt (persona & rules)"
    };
    const char* placeholders[6] = {
        "e.g. Coding Architect",
        "e.g. QWEN 2.5 CODER 7B",
        "Short summary shown on the AI Hub card...",
        "e.g. qwen2.5-coder-7b-q4_k_m.gguf",
        "https://huggingface.co/.../resolve/main/model.gguf",
        "You are an expert specialist..."
    };

    float fy = by + 68.0f * s;
    float innerW = boxW - 44.0f * s;

    for (int i = 0; i < 6; ++i) {
        fonts_.drawText(FontRole::Small, fieldLabels[i], bx + 22.0f * s, fy,
                        (builder_.activeField == i) ? acc : theme_.textSecondary);
        if (i == 5) {
            float btnW = 48.0f * s, btnH = 18.0f * s, gap = 6.0f * s;
            float rightX = bx + 22.0f * s + innerW;
            builderPromptPasteBtn_ = {rightX - btnW, fy - 2.0f * s, btnW, btnH};
            builderPromptCopyBtn_  = {builderPromptPasteBtn_.x - btnW - gap, fy - 2.0f * s, btnW, btnH};
            builderPromptClearBtn_ = {builderPromptCopyBtn_.x - btnW - gap, fy - 2.0f * s, btnW, btnH};
            auto drawPromptBtn = [&](const SDL_FRect& r, const char* lbl, bool danger = false) {
                bool hov = draw::pointInRect(mouseX_, mouseY_, r);
                draw::fillRoundedRect(renderer_, r, 5.0f * s,
                                      hov ? (danger ? theme_.statusErr : theme_.bgHover) : theme_.bgCard);
                draw::strokeRoundedRect(renderer_, r, 5.0f * s, 1.0f, theme_.border);
                float tw = 0.0f, th = 0.0f;
                fonts_.measureText(FontRole::Small, lbl, tw, th);
                fonts_.drawText(FontRole::Small, lbl, r.x + (r.w - tw) * 0.5f, r.y + (r.h - th) * 0.5f,
                                (hov && danger) ? theme_.textOnAccent : theme_.textSecondary);
            };
            drawPromptBtn(builderPromptClearBtn_, "Clear", true);
            drawPromptBtn(builderPromptCopyBtn_,  "Copy");
            drawPromptBtn(builderPromptPasteBtn_, "Paste");
        }
        fy += 17.0f * s;

        float promptH = std::max(90.0f * s, (by + boxH - 96.0f * s) - (by + 68.0f * s + 5 * (17.0f * s + 30.0f * s + 10.0f * s) + 17.0f * s + 10.0f * s));
        float fh = (i == 5) ? promptH : 30.0f * s;
        float fw = (i == 3) ? (innerW - 196.0f * s) : innerW;
        builderFieldRects_[i] = {bx + 22.0f * s, fy, fw, fh};

        bool active = (builder_.activeField == i);
        draw::fillRoundedRect(renderer_, builderFieldRects_[i], 8.0f * s, theme_.bgInput);
        draw::strokeRoundedRect(renderer_, builderFieldRects_[i], 8.0f * s, active ? 1.6f : 1.0f,
                                active ? acc : theme_.border);

        SDL_Rect fclip{
            static_cast<int>(builderFieldRects_[i].x + 6),
            static_cast<int>(builderFieldRects_[i].y + 2),
            std::max(1, static_cast<int>(builderFieldRects_[i].w - 12)),
            std::max(1, static_cast<int>(builderFieldRects_[i].h - 4))
        };
        SDL_SetRenderClipRect(renderer_, &fclip);

        const std::string& val = builder_.fields[static_cast<size_t>(i)];
        if (val.empty() && !active) {
            fonts_.drawText(FontRole::Body, placeholders[i],
                            builderFieldRects_[i].x + 10.0f * s, builderFieldRects_[i].y + 5.0f * s, theme_.textMuted);
        } else {
            std::string disp = val + ((active && std::fmod(animTime_, 1.0f) < 0.6f) ? "|" : "");
            if (i == 5) {
                auto lines = fonts_.wrapText(FontRole::Small, disp, fw - 20.0f * s);
                float lh = fonts_.lineHeight(FontRole::Small);
                size_t maxVisible = static_cast<size_t>(std::max(1.0f, (fh - 10.0f * s) / lh));
                size_t startIdx = (lines.size() > maxVisible) ? (lines.size() - maxVisible) : 0;
                float ly = builderFieldRects_[i].y + 5.0f * s;
                for (size_t k = startIdx; k < lines.size(); ++k) {
                    fonts_.drawText(FontRole::Small, lines[k].text, builderFieldRects_[i].x + 10.0f * s, ly, theme_.textPrimary);
                    ly += lh;
                }
            } else {
                fonts_.drawText(FontRole::Body, disp,
                                builderFieldRects_[i].x + 10.0f * s, builderFieldRects_[i].y + 5.0f * s, theme_.textPrimary);
            }
        }
        SDL_SetRenderClipRect(renderer_, nullptr);

        if (i == 3) {
            builderPickModelBtn_ = {builderFieldRects_[i].x + fw + 6.0f * s, fy, 92.0f * s, fh};
            builderBrowseGgufBtn_ = {builderPickModelBtn_.x + 98.0f * s, fy, 92.0f * s, fh};

            bool pHov = draw::pointInRect(mouseX_, mouseY_, builderPickModelBtn_);
            draw::fillRoundedRect(renderer_, builderPickModelBtn_, 8.0f * s, pHov ? theme_.bgHover : theme_.bgCard);
            draw::strokeRoundedRect(renderer_, builderPickModelBtn_, 8.0f * s, 1.0f, theme_.border);
            fonts_.drawText(FontRole::Small, "Cycle /models", builderPickModelBtn_.x + 8.0f * s, fy + 7.0f * s, theme_.textSecondary);

            bool bHov = draw::pointInRect(mouseX_, mouseY_, builderBrowseGgufBtn_);
            draw::fillRoundedRect(renderer_, builderBrowseGgufBtn_, 8.0f * s, bHov ? theme_.bgHover : theme_.bgCard);
            draw::strokeRoundedRect(renderer_, builderBrowseGgufBtn_, 8.0f * s, 1.0f, theme_.border);
            fonts_.drawText(FontRole::Small, "Browse .gguf", builderBrowseGgufBtn_.x + 9.0f * s, fy + 7.0f * s, theme_.textSecondary);
        }

        fy += fh + 10.0f * s;
    }

    // Accent swatches & Animated Avatar style picker
    fonts_.drawText(FontRole::Small, "Accent Color:", bx + 22.0f * s, fy + 4.0f * s, theme_.textSecondary);
    float swX = bx + 114.0f * s;
    for (int i = 0; i < 6; ++i) {
        builderAccentRects_[i] = {swX + i * 28.0f * s, fy, 22.0f * s, 22.0f * s};
        draw::fillCircle(renderer_, builderAccentRects_[i].x + 11.0f * s, builderAccentRects_[i].y + 11.0f * s,
                         9.5f * s, presets[i].primary, 18);
        if (builder_.accentIdx == i) {
            draw::strokeCircle(renderer_, builderAccentRects_[i].x + 11.0f * s, builderAccentRects_[i].y + 11.0f * s,
                               11.5f * s, 2.0f, theme_.textPrimary, 20);
        }
    }

    float icX = bx + 298.0f * s;
    fonts_.drawText(FontRole::Small, "Avatar:", icX, fy + 4.0f * s, theme_.textSecondary);
    icX += 50.0f * s;
    for (int i = 0; i < 6; ++i) {
        DomainIcon di = domainIconFromInt(i);
        const char* nm = domainIconName(di);
        float iw = 50.0f * s;
        builderIconRects_[i] = {icX, fy - 1.0f * s, iw, 24.0f * s};
        bool sel = (builder_.icon == di);
        draw::fillRoundedRect(renderer_, builderIconRects_[i], 6.0f * s, sel ? withAlpha(acc, 52) : theme_.bgCard);
        draw::strokeRoundedRect(renderer_, builderIconRects_[i], 6.0f * s, 1.0f, sel ? acc : theme_.border);
        float tw = 0.0f, th = 0.0f;
        fonts_.measureText(FontRole::Small, nm, tw, th);
        fonts_.drawText(FontRole::Small, nm, icX + (iw - tw) * 0.5f, fy + 3.0f * s, sel ? acc : theme_.textSecondary);
        icX += iw + 4.0f * s;
    }

    // Save / Cancel / Delete buttons
    float btnY = by + boxH - 48.0f * s;
    builderSaveBtn_   = {bx + boxW - 156.0f * s, btnY, 134.0f * s, 34.0f * s};
    builderCancelBtn_ = {builderSaveBtn_.x - 98.0f * s, btnY, 90.0f * s, 34.0f * s};

    draw::fillRoundedRect(renderer_, builderSaveBtn_, 10.0f * s, acc);
    float stw = 0.0f, sth = 0.0f;
    fonts_.measureText(FontRole::BodyBold, "Save Specialist", stw, sth);
    fonts_.drawText(FontRole::BodyBold, "Save Specialist",
                    builderSaveBtn_.x + (builderSaveBtn_.w - stw) * 0.5f,
                    builderSaveBtn_.y + (builderSaveBtn_.h - sth) * 0.5f, theme_.textOnAccent);

    draw::fillRoundedRect(renderer_, builderCancelBtn_, 10.0f * s, theme_.bgCard);
    draw::strokeRoundedRect(renderer_, builderCancelBtn_, 10.0f * s, 1.0f, theme_.border);
    fonts_.drawText(FontRole::Body, "Cancel", builderCancelBtn_.x + 20.0f * s, builderCancelBtn_.y + 7.0f * s, theme_.textSecondary);

    if (builder_.editingDomainIdx >= 0) {
        builderDeleteBtn_ = {bx + 22.0f * s, btnY, 112.0f * s, 34.0f * s};
        draw::fillRoundedRect(renderer_, builderDeleteBtn_, 10.0f * s, theme_.statusErr);
        fonts_.drawText(FontRole::BodyBold, "Delete Room", builderDeleteBtn_.x + 11.0f * s, builderDeleteBtn_.y + 7.0f * s, theme_.textOnAccent);
    } else {
        builderDeleteBtn_ = {};
    }
}

void App::renderHwInspectorOverlay(float winW, float winH) {
    float s = displayScale_;
    draw::fillRect(renderer_, {0, 0, winW, winH}, SDL_Color{0, 0, 0, 145});

    float boxW = std::min(winW - 40.0f * s, 560.0f * s);
    float boxH = 380.0f * s;
    float bx = (winW - boxW) * 0.5f, by = (winH - boxH) * 0.5f;
    SDL_FRect box{bx, by, boxW, boxH};
    draw::fillRoundedRect(renderer_, box, 16.0f * s, theme_.bgSecondary);
    draw::strokeRoundedRect(renderer_, box, 16.0f * s, 1.6f, theme_.accent);

    fonts_.drawText(FontRole::Heading, "Hardware & GGUF Memory Fit Inspector", bx + 20.0f * s, by + 16.0f * s, theme_.textPrimary);
    fonts_.drawText(FontRole::Small, "Click anywhere or press Esc to close", bx + boxW - 215.0f * s, by + 20.0f * s, theme_.textMuted);

    float y = by + 54.0f * s;
    auto row = [&](const char* k, const std::string& v, SDL_Color vc) {
        fonts_.drawText(FontRole::Small, k, bx + 20.0f * s, y, theme_.textMuted);
        fonts_.drawText(FontRole::Body, v, bx + 185.0f * s, y - 2.0f * s, vc);
        y += 25.0f * s;
    };

    row("CPU Model", hwReport_.cpuName, theme_.textPrimary);
    row("SIMD Instruction Set", hwReport_.cpuIsa, theme_.accent);
    row("CPU Topology", std::to_string(hwReport_.physicalCores) + " Physical (" +
                        std::to_string(hwReport_.perfCores) + " Perf) / " +
                        std::to_string(hwReport_.logicalThreads) + " Threads", theme_.textSecondary);
    row("System RAM", formatBytes(hwReport_.ramAvailableBytes) + " available / " +
                      formatBytes(hwReport_.ramTotalBytes) + " total", theme_.textSecondary);
    row("Primary Accelerator", hwReport_.primaryBackend + " (" + hwReport_.primaryGpuName + ")",
        hwReport_.supportsGpuOffload ? theme_.statusOk : theme_.textSecondary);
    if (hwReport_.vramTotalBytes > 0) {
        row("GPU VRAM", formatBytes(hwReport_.vramFreeBytes) + " free / " + formatBytes(hwReport_.vramTotalBytes), theme_.textSecondary);
    }

    y += 8.0f * s;
    draw::fillRect(renderer_, {bx + 20.0f * s, y, boxW - 40.0f * s, 1.0f}, theme_.border);
    y += 12.0f * s;

    if (activeFitPlan_.valid) {
        std::string fname = pathToUtf8(pathFromUtf8(activeFitPath_).filename());
        row("Inspected GGUF", fname, theme_.textPrimary);
        row("Architecture & Quant", activeFitPlan_.architecture + " · " + activeFitPlan_.quantName +
                                    " (" + std::to_string(activeFitPlan_.nLayer) + " layers)", theme_.textSecondary);
        row("Weights + Est. KV", formatBytes(activeFitPlan_.fileSizeBytes) + " weights + " +
                                 formatBytes(activeFitPlan_.estKvCacheBytes) + " KV cache", theme_.textSecondary);
        row("Hardware Fit Status",
            activeFitPlan_.canLoad
                ? (activeFitPlan_.fitsFullGpu ? "FITS FULL GPU" : (activeFitPlan_.fitsHybrid ? "FITS HYBRID GPU+CPU" : "FITS SYSTEM RAM (CPU)"))
                : "MEMORY WARNING / OOM RISK",
            activeFitPlan_.canLoad ? theme_.statusOk : theme_.statusErr);
        if (!activeFitPlan_.reason.empty()) {
            fonts_.drawText(FontRole::Small, activeFitPlan_.reason, bx + 20.0f * s, y + 4.0f * s, theme_.textMuted);
        }
    } else {
        fonts_.drawText(FontRole::Body, "Place or select a .gguf model in /models/ to inspect exact RAM/VRAM fit.",
                        bx + 20.0f * s, y + 10.0f * s, theme_.textMuted);
    }
}

void App::renderFullScreenLoading(float winW, float winH, float progress,
                                  const std::string& title, const std::string& sub) {
    float s = displayScale_;
    const auto& dom = domains_[static_cast<size_t>(activeDomainIdx_)];
    SDL_Color acc = dom.accent;

    float cx = winW * 0.5f;
    float cy = winH * 0.44f;

    for (int ring = 0; ring < 3; ++ring) {
        float r = (56.0f + ring * 34.0f) * s;
        float startA = animTime_ * (1.4f - ring * 0.45f) + ring * 1.1f;
        draw::strokeCircle(renderer_, cx, cy, r, 2.0f * s, withAlpha(acc, 35), 48);
        draw::strokeArc(renderer_, cx, cy, r, 4.0f * s, startA, startA + 2.2f,
                        withAlpha(acc, static_cast<Uint8>(220 - ring * 45)), 40);
    }

    for (int p = 0; p < 10; ++p) {
        float ang = animTime_ * 1.8f + p * 0.628318f;
        float rad = (76.0f + 22.0f * std::sin(animTime_ * 2.5f + p)) * s;
        draw::fillCircle(renderer_, cx + std::cos(ang) * rad, cy + std::sin(ang) * rad,
                         3.5f * s, withAlpha(acc, 200), 12);
    }

    draw::fillCircle(renderer_, cx, cy, 36.0f * s, withAlpha(acc, 45), 32);
    draw::fillCircle(renderer_, cx, cy, 18.0f * s, acc, 24);

    float tw = 0.0f, th = 0.0f;
    fonts_.measureText(FontRole::Title, title, tw, th);
    fonts_.drawText(FontRole::Title, title, (winW - tw) * 0.5f, cy + 135.0f * s, theme_.textPrimary);

    float sw = 0.0f, sh = 0.0f;
    fonts_.measureText(FontRole::Body, sub, sw, sh);
    fonts_.drawText(FontRole::Body, sub, (winW - sw) * 0.5f, cy + 172.0f * s, theme_.textSecondary);

    float barW = std::min(420.0f * s, winW - 80.0f);
    SDL_FRect barBg{(winW - barW) * 0.5f, cy + 210.0f * s, barW, 10.0f * s};
    draw::fillRoundedRect(renderer_, barBg, 5.0f * s, theme_.bgCard);
    float fillRatio = (progress > 0.01f) ? progress : (0.25f + 0.15f * std::sin(animTime_ * 4.0f));
    draw::fillRoundedRect(renderer_, {barBg.x, barBg.y, barBg.w * std::clamp(fillRatio, 0.05f, 1.0f), barBg.h},
                          5.0f * s, acc);

    float cw = 110.0f * s, ch = 36.0f * s;
    cancelLoadBtnRect_ = {(winW - cw) * 0.5f, cy + 240.0f * s, cw, ch};
    bool hov = draw::pointInRect(mouseX_, mouseY_, cancelLoadBtnRect_);
    draw::fillRoundedRect(renderer_, cancelLoadBtnRect_, 10.0f * s, hov ? theme_.bgHover : theme_.bgCard);
    draw::strokeRoundedRect(renderer_, cancelLoadBtnRect_, 10.0f * s, 1.0f, theme_.border);
    float bw = 0.0f, bh = 0.0f;
    fonts_.measureText(FontRole::Body, "Cancel", bw, bh);
    fonts_.drawText(FontRole::Body, "Cancel",
                    cancelLoadBtnRect_.x + (cw - bw) * 0.5f,
                    cancelLoadBtnRect_.y + (ch - bh) * 0.5f, theme_.textPrimary);
}

void App::renderSettingsOverlay(float winW, float winH) {
    float s = displayScale_;
    draw::fillRect(renderer_, {0, 0, winW, winH}, SDL_Color{0, 0, 0, 120});
    float boxW = 520.0f * s, boxH = 340.0f * s;
    float bx = (winW - boxW) * 0.5f, by = (winH - boxH) * 0.5f;
    SDL_FRect box{bx, by, boxW, boxH};
    draw::fillRoundedRect(renderer_, box, 16.0f * s, theme_.bgSecondary);
    draw::strokeRoundedRect(renderer_, box, 16.0f * s, 1.5f, theme_.accent);
    fonts_.drawText(FontRole::Heading, "Inference Settings", bx + 18.0f * s, by + 16.0f * s, theme_.textPrimary);

    const char* labels[4] = {"Temperature", "Max Tokens", "Context Size", "CPU Threads"};
    const char* hints[4] = {
        "Lower = factual & focused | Higher = creative & varied (rec: 0.20-0.35)",
        "Lower = shorter, faster replies | Higher = longer, detailed answers",
        "Lower = faster load & less RAM | Higher = longer memory (reload model)",
        "Lower = leaves CPU free | Higher = faster speed up to physical cores"
    };
    char vals[4][32];
    std::snprintf(vals[0], 32, "%.2f", settings_.temperature);
    std::snprintf(vals[1], 32, "%d", settings_.maxTokens);
    std::snprintf(vals[2], 32, "%d", settings_.contextSize);
    std::snprintf(vals[3], 32, "%d", settings_.threads);

    float rowY = by + 56.0f * s;
    float btnSz = 28.0f * s;
    float minusX = bx + boxW - 120.0f * s;
    float plusX = bx + boxW - 44.0f * s;
    for (int row = 0; row < 4; ++row) {
        float y = rowY + row * 64.0f * s;
        fonts_.drawText(FontRole::BodyBold, labels[row], bx + 18.0f * s, y + 2.0f * s, theme_.textPrimary);
        fonts_.drawText(FontRole::Small, hints[row], bx + 18.0f * s, y + 28.0f * s, theme_.textMuted);
        SDL_FRect mR{minusX, y, btnSz, btnSz};
        SDL_FRect pR{plusX, y, btnSz, btnSz};
        draw::fillRoundedRect(renderer_, mR, 6.0f * s, theme_.bgCard);
        draw::fillRoundedRect(renderer_, pR, 6.0f * s, theme_.bgCard);
        fonts_.drawText(FontRole::BodyBold, "-", mR.x + 10.0f * s, mR.y + 4.0f * s, theme_.textPrimary);
        fonts_.drawText(FontRole::BodyBold, "+", pR.x + 9.0f * s, pR.y + 4.0f * s, theme_.textPrimary);
        fonts_.drawText(FontRole::Body, vals[row], minusX + 34.0f * s, y + 4.0f * s, theme_.accent);
    }
}

void App::shutdown() {
    cancelActiveDownload();
    if (downloadThread_.joinable()) {
        downloadThread_.join();
    }
    saveChatHistory();
    engine_.unloadModel();
    fonts_.shutdown();

    if (arrowCursor_) { SDL_DestroyCursor(arrowCursor_); arrowCursor_ = nullptr; }
    if (handCursor_)  { SDL_DestroyCursor(handCursor_);  handCursor_  = nullptr; }
    if (ibeamCursor_) { SDL_DestroyCursor(ibeamCursor_); ibeamCursor_ = nullptr; }
    if (renderer_)    { SDL_DestroyRenderer(renderer_);  renderer_    = nullptr; }
    if (window_)      { SDL_DestroyWindow(window_);      window_      = nullptr; }
    SDL_Quit();
}

} // namespace medai
