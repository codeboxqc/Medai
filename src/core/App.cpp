#include "core/App.hpp"
#include "core/PathUtf8.hpp"
#include "ui/DrawPrimitives.hpp"
#include <algorithm>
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
#else
    #include <csignal>
    #include <sys/types.h>
    #include <sys/wait.h>
    #include <unistd.h>
#endif

namespace medai {

namespace {

constexpr const char* kAppVersion = "v1.0.0";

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

// Cross-platform cancellable curl download with zero shell injection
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

    std::string winTitle = std::string("MedAI ") + kAppVersion + " — Local AI Specialist Hub (SDL3)";
    if (!SDL_CreateWindowAndRenderer(winTitle.c_str(),
                                     1280, 820,
                                     SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY,
                                     &window_, &renderer_)) {
        SDL_Log("SDL_CreateWindowAndRenderer failed: %s", SDL_GetError());
        return false;
    }

    SDL_SetWindowMinimumSize(window_, 760, 560);
    SDL_SetRenderVSync(renderer_, 1);

    displayScale_ = SDL_GetWindowDisplayScale(window_);
    if (displayScale_ <= 0.0f) displayScale_ = 1.0f;

    arrowCursor_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
    handCursor_  = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
    ibeamCursor_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_TEXT);

    const char* rawBase = SDL_GetBasePath();
    baseDir_ = rawBase ? std::string(rawBase) : pathToUtf8(std::filesystem::current_path());

    // Ensure ggml dynamic backend discovery finds ggml-cpu/cuda/vulkan/metal next to the executable on any OS
    if (SDL_Environment* env = SDL_GetEnvironment()) {
        SDL_SetEnvironmentVariable(env, "GGML_BACKEND_DIR", baseDir_.c_str(), false);
    }

    settingsStore_.init(baseDir_);
    settings_ = settingsStore_.loadSettings();
    applyTheme(settings_.theme, settings_.accentIndex);

    fonts_.init(renderer_, displayScale_);
    modelMgr_.init(baseDir_);
    domains_ = getDefaultAiDomains();
    inHub_ = true;

    std::vector<DropdownItem> themeItems;
    for (int i = 0; i < static_cast<int>(ThemeId::Count); ++i) {
        themeItems.push_back({themeName(static_cast<ThemeId>(i)), ""});
    }
    themeDropdown_.setItems(std::move(themeItems));
    themeDropdown_.setSelectedIndex(static_cast<int>(settings_.theme));

    refreshModelList();

    for (size_t i = 0; i < domains_.size() && i < 4; ++i) {
        auto saved = settingsStore_.loadHistory(domains_[i].id);
        for (const auto& r : saved) {
            roomMessages_[i].push_back({r.role == "user", r.text, r.modelName, r.timestamp, false});
        }
    }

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
}

void App::applyTheme(ThemeId id, int accentIdx) {
    settings_.theme = id;
    settings_.accentIndex = accentIdx;
    theme_ = buildTheme(id, accentIdx);
    settingsStore_.saveSettings(settings_);
}

void App::loadSelectedModel() {
    int idx = modelDropdown_.selectedIndex();
    const auto& models = modelMgr_.models();
    if (idx < 0 || idx >= static_cast<int>(models.size())) {
        startModelDownload();
        return;
    }

    const auto& chosen = models[idx];
    settings_.lastModel = chosen.filename;
    settingsStore_.saveSettings(settings_);

    // Fast path: if this exact GGUF is already resident in memory, enter room immediately (0 ms)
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
    if (downloadThread_.joinable()) {
        downloadThread_.join();
    }
    const auto& dom = domains_[activeDomainIdx_];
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

    if (activeDomainIdx_ >= 0 && activeDomainIdx_ < 4) {
        roomMessages_[activeDomainIdx_] = chat_.messages();
    }
    activeDomainIdx_ = idx;
    if (idx < 4) {
        chat_.setMessages(roomMessages_[idx]);
    }

    const auto& dom = domains_[idx];
    if (dom.icon == DomainIcon::Medical) {
        chat_.setDomainLabels("MEDICAL QUESTION", "AI MEDICAL EXPLANATION", "Your Local Medical AI Assistant", true);
    } else if (dom.icon == DomainIcon::Math) {
        chat_.setDomainLabels("MATHEMATICAL QUESTION", "AI MATH EXPLANATION", "Your Local Mathematics AI", false);
    } else if (dom.icon == DomainIcon::Physics) {
        chat_.setDomainLabels("PHYSICS QUESTION", "AI PHYSICS EXPLANATION", "Your Local Physics AI", false);
    } else {
        chat_.setDomainLabels("SCIENCE QUESTION", "AI SCIENCE EXPLANATION", "Your Local MegaScience AI", false);
    }

    composer_.setDomain(dom.icon);
    theme_.accent = dom.accent;
    theme_.accentSoft = withAlpha(theme_.accent, 42);

    int modelIdx = modelMgr_.findIndexByFilename(dom.modelFilename);
    if (modelIdx >= 0) {
        modelDropdown_.setSelectedIndex(modelIdx);
        loadSelectedModel();
    } else {
        startModelDownload();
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
    const std::string& sysPrompt = domains_[activeDomainIdx_].systemPrompt;
    engine_.startGenerationAsync(turns, cfg, sysPrompt, settings_.showThinking);
}

void App::regenerateFromMessage(int msgIdx) {
    if (engine_.state() != EngineState::Ready) return;
    auto msgs = chat_.messages();
    if (msgIdx < 0 || msgIdx >= static_cast<int>(msgs.size()) || msgs[msgIdx].isUser) return;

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
    const std::string& sysPrompt = domains_[activeDomainIdx_].systemPrompt;
    engine_.startGenerationAsync(turns, cfg, sysPrompt, settings_.showThinking);
}

void App::saveChatHistory() {
    if (activeDomainIdx_ >= 0 && activeDomainIdx_ < 4) {
        roomMessages_[activeDomainIdx_] = chat_.messages();
    }
    std::vector<ChatRecord> records;
    records.reserve(chat_.messages().size());
    for (const auto& m : chat_.messages()) {
        if (!m.text.empty()) {
            records.push_back({m.isUser ? "user" : "assistant", m.text, m.modelName, m.timestamp});
        }
    }
    settingsStore_.saveHistory(records, domains_[activeDomainIdx_].id);
}

void App::exportCurrentChat() {
    const auto& msgs = chat_.messages();
    if (msgs.empty()) {
        showToast("Nothing to export in this room");
        return;
    }
    std::filesystem::path outPath = pathFromUtf8(settingsStore_.configDir()) /
                                    pathFromUtf8("export_" + domains_[activeDomainIdx_].id + ".md");
    std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        showToast("Failed to write export file");
        return;
    }
    out << "# " << domains_[activeDomainIdx_].title << " — Conversation Export\n\n";
    for (const auto& m : msgs) {
        out << (m.isUser ? "## User\n" : "## AI\n") << m.text << "\n\n";
    }
    showToast("Exported to " + pathToUtf8(outPath.filename()));
}

void App::openTextFileDialog() {
    static const SDL_DialogFileFilter filters[] = {
        {"Text files", "txt;md;csv;log;json;cpp;h;py"},
        {"All files", "*"}
    };
    SDL_ShowOpenFileDialog(
        [](void* userdata, const char* const* filelist, int filter) {
            (void)filter;
            auto* self = static_cast<App*>(userdata);
            if (!filelist || !filelist[0]) return;
            std::ifstream in(pathFromUtf8(filelist[0]), std::ios::binary);
            if (!in.is_open()) return;
            std::ostringstream ss;
            ss << in.rdbuf();
            std::string content = ss.str();
            if (content.size() > 16000) {
                content.resize(16000);
                content += "\n\n[Truncated at 16 KB]";
            }
            std::string fname = pathToUtf8(pathFromUtf8(filelist[0]).filename());
            std::lock_guard<std::mutex> lock(self->fileMutex_);
            self->pendingFilePrompt_ = "Please analyze the following file (" + fname + "):\n\n" + content;
        },
        this, window_, filters, 2, nullptr, false
    );
}

void App::showToast(const std::string& msg) {
    toastText_ = msg;
    toastTimer_ = 2.6f;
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

        // Safety cap if VSync is unavailable on software/headless renderers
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

    if (ev.type == SDL_EVENT_KEY_DOWN) {
        bool ctrl = (ev.key.mod & SDL_KMOD_CTRL) || (ev.key.mod & SDL_KMOD_GUI);
        if (ev.key.key == SDLK_ESCAPE) {
            modelDropdown_.close();
            themeDropdown_.close();
            if (showSettings_) {
                showSettings_ = false;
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
            for (size_t i = 0; i < domains_.size() && i < 8; ++i) {
                if (draw::pointInRect(mx, my, domainCardRects_[i])) {
                    selectDomain(static_cast<int>(i));
                    return;
                }
            }
            return;
        }

        if (draw::pointInRect(mx, my, hubBtnRect_)) {
            if (activeDomainIdx_ >= 0 && activeDomainIdx_ < 4) {
                roomMessages_[activeDomainIdx_] = chat_.messages();
            }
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
                showToast("Conversation cleared");
            }
            return;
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
    float sidebarW = compact ? 0.0f : std::clamp(winW * 0.27f, 275.0f * displayScale_, 345.0f * displayScale_);
    float rightX = compact ? pad : (pad + sidebarW + pad);
    float rightW = winW - rightX - pad;
    float composerH = 114.0f * displayScale_;
    float chatTop = compact ? (topBarH + pad + 170.0f * displayScale_) : (topBarH + pad);
    SDL_FRect chatRect{rightX, chatTop, rightW, std::max(140.0f, winH - chatTop - composerH - pad * 2.0f)};
    SDL_FRect compRect{rightX, chatRect.y + chatRect.h + pad * 0.7f, rightW, composerH};

    ChatAction cact = chat_.handleEvent(ev, chatRect, fonts_, displayScale_);
    if (cact.type == ChatAction::Type::CopyFullMessage ||
        cact.type == ChatAction::Type::CopyParagraph ||
        cact.type == ChatAction::Type::CopySelection) {
        SDL_SetClipboardText(cact.payload.c_str());
        showToast(cact.type == ChatAction::Type::CopySelection ? "Copied selected text"
                  : (cact.type == ChatAction::Type::CopyParagraph ? "Copied paragraph" : "Copied AI response"));
        return;
    } else if (cact.type == ChatAction::Type::RegenerateFromMessage) {
        regenerateFromMessage(cact.messageIndex);
        return;
    }

    ComposerAction pact = composer_.handleEvent(ev, window_, compRect, fonts_,
                                                engine_.state() == EngineState::Generating, displayScale_);
    const DomainIcon domIcon = domains_[activeDomainIdx_].icon;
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
            else composer_.setText("Explain the pathophysiology of ");
            break;
        case ComposerAction::QuickPromptSymptoms:
            if (domIcon == DomainIcon::Math) composer_.setText("Solve the following equation step by step and verify all roots: ");
            else if (domIcon == DomainIcon::Physics) composer_.setText("Explain the governing physical laws and boundary conditions for ");
            else if (domIcon == DomainIcon::MegaScience) composer_.setText("Explain the molecular and cellular mechanism of ");
            else composer_.setText("Explain the typical symptoms, red flags, and medical terminology for ");
            break;
        case ComposerAction::QuickPromptReport:
            if (domIcon == DomainIcon::Math) composer_.setText("Explain the geometric and algebraic intuition behind ");
            else if (domIcon == DomainIcon::Physics) composer_.setText("Perform a dimensional analysis and units verification for ");
            else if (domIcon == DomainIcon::MegaScience) composer_.setText("Compare and contrast the scientific principles of ");
            else composer_.setText("Create a structured educational medical overview (definition, etiology, mechanism, workup, and management principles) for ");
            break;
        case ComposerAction::QuickPromptMcq:
            if (domIcon == DomainIcon::Math) composer_.setText("Create a challenging mathematics practice problem with a full worked solution on ");
            else if (domIcon == DomainIcon::Physics) composer_.setText("Walk through a physics thought experiment illustrating ");
            else if (domIcon == DomainIcon::MegaScience) composer_.setText("Create structured scientific research study notes on ");
            else composer_.setText("Generate a medical multiple-choice practice question with 4 options and an educational explanation on ");
            break;
        default:
            break;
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
            showToast("Download failed (check internet / curl)");
        }
    }

    memPollTimer_ += dt;
    if (memPollTimer_ >= 0.75f) {
        memPollTimer_ = 0.0f;
        memSnap_ = querySystemMemory();
    }

    {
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

    EnginePollUpdate up = engine_.poll();
    engineTelem_ = up.telemetry;
    if (up.loadFinished && up.state == EngineState::Ready) {
        inHub_ = false;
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
    if (downloadingModel_.load(std::memory_order_acquire) || up.state == EngineState::Loading) {
        hoverHand = draw::pointInRect(mouseX_, mouseY_, cancelLoadBtnRect_);
    } else if (inHub_) {
        for (size_t i = 0; i < domains_.size() && i < 8; ++i) {
            if (draw::pointInRect(mouseX_, mouseY_, domainCardRects_[i])) {
                hoverHand = true;
                break;
            }
        }
    } else {
        hoverHand = composer_.isHoveringInteractive(mouseX_, mouseY_) ||
                    chat_.isHoveringInteractive(mouseX_, mouseY_) ||
                    draw::pointInRect(mouseX_, mouseY_, hubBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, loadBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, refreshBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, thinkBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, fileBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, exportBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, settingsBtnRect_) ||
                    draw::pointInRect(mouseX_, mouseY_, clearBtnRect_) ||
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

    if (downloadingModel_.load(std::memory_order_acquire) || engine_.state() == EngineState::Loading) {
        bool isDl = downloadingModel_.load(std::memory_order_acquire);
        std::string title = isDl ? ("Downloading " + domains_[activeDomainIdx_].title)
                                 : ("Loading " + domains_[activeDomainIdx_].title);
        std::string sub;
        if (isDl) {
            uint64_t dlBytes = downloadedBytes_.load(std::memory_order_acquire);
            sub = "Fetching " + downloadTargetFilename_ + " (" + formatBytes(dlBytes) + " downloaded)...";
        } else {
            sub = "Mapping " + domains_[activeDomainIdx_].modelFilename + " into memory...";
        }
        auto pollUp = engine_.poll();
        renderFullScreenLoading(winW, winH, isDl ? 0.0f : pollUp.loadProgress, title, sub);
        SDL_RenderPresent(renderer_);
        return;
    }

    if (inHub_) {
        renderDomainHub(winW, winH);
        if (toastTimer_ > 0.0f && !toastText_.empty()) {
            float tw = 0.0f, th = 0.0f;
            fonts_.measureText(FontRole::Body, toastText_, tw, th);
            float boxW = std::min(winW - 40.0f, tw + 32.0f * s);
            float boxH = th + 16.0f * s;
            SDL_FRect toastRect{(winW - boxW) * 0.5f, 18.0f * s, boxW, boxH};
            draw::fillRoundedRect(renderer_, toastRect, 10.0f * s, theme_.bgCard);
            draw::strokeRoundedRect(renderer_, toastRect, 10.0f * s, 1.4f, theme_.accent);
            fonts_.drawText(FontRole::Body, toastText_, toastRect.x + 16.0f * s, toastRect.y + 8.0f * s, theme_.textPrimary);
        }
        SDL_RenderPresent(renderer_);
        return;
    }

    const float pad = 16.0f * s;
    const float topBarH = 62.0f * s;

    // 1. Top Navigation & Model Bar
    SDL_FRect topBar{0, 0, winW, topBarH};
    draw::fillRect(renderer_, topBar, theme_.bgSecondary);
    draw::fillRect(renderer_, {0, topBarH - 1.0f, winW, 1.0f}, theme_.border);

    fonts_.drawText(FontRole::Title, "MedAI", pad, 10.0f * s, theme_.textPrimary);
    SDL_FRect badge{pad + 86.0f * s, 15.0f * s, 82.0f * s, 22.0f * s};
    draw::fillRoundedRect(renderer_, badge, 6.0f * s, theme_.accentSoft);
    fonts_.drawText(FontRole::Small, "LOCAL AI", badge.x + 11.0f * s, badge.y + 4.0f * s, theme_.accent);

    hubBtnRect_ = {badge.x + badge.w + 10.0f * s, (topBarH - 30.0f * s) * 0.5f, 64.0f * s, 30.0f * s};
    bool hovHub = draw::pointInRect(mouseX_, mouseY_, hubBtnRect_);
    draw::fillRoundedRect(renderer_, hubBtnRect_, 8.0f * s, hovHub ? theme_.bgHover : theme_.bgCard);
    draw::strokeRoundedRect(renderer_, hubBtnRect_, 8.0f * s, 1.0f, theme_.border);
    fonts_.drawText(FontRole::Small, "4-Hub", hubBtnRect_.x + 13.0f * s, hubBtnRect_.y + 8.0f * s, theme_.textSecondary);

    float rightEdge = winW - pad;
    float ctrlH = 34.0f * s;
    float ctrlY = (topBarH - ctrlH) * 0.5f;

    float clearW = 58.0f * s;
    clearBtnRect_ = {rightEdge - clearW, ctrlY, clearW, ctrlH};
    rightEdge -= clearW + 6.0f * s;

    float cfgW = 48.0f * s;
    settingsBtnRect_ = {rightEdge - cfgW, ctrlY, cfgW, ctrlH};
    rightEdge -= cfgW + 6.0f * s;

    float expW = 52.0f * s;
    exportBtnRect_ = {rightEdge - expW, ctrlY, expW, ctrlH};
    rightEdge -= expW + 6.0f * s;

    float fileW = 52.0f * s;
    fileBtnRect_ = {rightEdge - fileW, ctrlY, fileW, ctrlH};
    rightEdge -= fileW + 6.0f * s;

    float thinkW = 82.0f * s;
    thinkBtnRect_ = {rightEdge - thinkW, ctrlY, thinkW, ctrlH};
    rightEdge -= thinkW + 6.0f * s;

    float themeW = 140.0f * s;
    themeDropdownRect_ = {rightEdge - themeW, ctrlY, themeW, ctrlH};
    rightEdge -= themeW + 8.0f * s;

    float refW = 64.0f * s;
    refreshBtnRect_ = {rightEdge - refW, ctrlY, refW, ctrlH};
    rightEdge -= refW + 6.0f * s;

    float loadW = 80.0f * s;
    loadBtnRect_ = {rightEdge - loadW, ctrlY, loadW, ctrlH};
    rightEdge -= loadW + 6.0f * s;

    float modelW = std::clamp(rightEdge - (hubBtnRect_.x + hubBtnRect_.w + 12.0f * s), 130.0f * s, 260.0f * s);
    modelDropdownRect_ = {rightEdge - modelW, ctrlY, modelW, ctrlH};

    modelDropdown_.renderAnchor(renderer_, modelDropdownRect_, "Select GGUF Model...", theme_, fonts_, s);
    themeDropdown_.renderAnchor(renderer_, themeDropdownRect_, "Theme", theme_, fonts_, s);

    EngineState st = engine_.state();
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

    auto drawSubBtn = [&](const SDL_FRect& r, const char* txt) {
        bool hov = draw::pointInRect(mouseX_, mouseY_, r);
        draw::fillRoundedRect(renderer_, r, 10.0f * s, hov ? theme_.bgHover : theme_.bgCard);
        draw::strokeRoundedRect(renderer_, r, 10.0f * s, 1.0f, theme_.border);
        float tw = 0.0f, th = 0.0f;
        fonts_.measureText(FontRole::Small, txt, tw, th);
        fonts_.drawText(FontRole::Small, txt, r.x + (r.w - tw) * 0.5f, r.y + (r.h - th) * 0.5f, theme_.textSecondary);
    };
    drawSubBtn(refreshBtnRect_, "Scan");
    drawSubBtn(thinkBtnRect_, settings_.showThinking ? "Think: ON" : "Think: OFF");
    drawSubBtn(fileBtnRect_, "File");
    drawSubBtn(exportBtnRect_, "Exp");
    drawSubBtn(settingsBtnRect_, "Cfg");
    drawSubBtn(clearBtnRect_, "Clear");

    // 2. Responsive Main Split (Sidebar Specialist + Telemetry | Chat + Composer)
    bool compact = (winW < 920.0f * s);
    float sidebarW = compact ? (winW - pad * 2.0f) : std::clamp(winW * 0.27f, 275.0f * s, 345.0f * s);

    if (!compact) {
        float docH = std::clamp((winH - topBarH - pad * 3.0f) * 0.55f, 235.0f * s, 375.0f * s);
        SDL_FRect docRect{pad, topBarH + pad, sidebarW, docH};
        doctor_.render(renderer_, docRect, theme_, fonts_, s, domains_[activeDomainIdx_].icon);

        SDL_FRect infoRect{pad, docRect.y + docRect.h + pad, sidebarW,
                           std::max(140.0f, winH - (docRect.y + docRect.h + pad * 2.0f))};
        draw::fillRoundedRect(renderer_, infoRect, 16.0f * s, theme_.bgSecondary);
        draw::strokeRoundedRect(renderer_, infoRect, 16.0f * s, 1.0f, theme_.border);

        float ix = infoRect.x + 14.0f * s;
        float iy = infoRect.y + 14.0f * s;
        fonts_.drawText(FontRole::Small, "LOCAL INFERENCE & SYSTEM", ix, iy, theme_.accent);
        iy += 22.0f * s;

        auto meta = engine_.loadedMetadata();
        std::string mdlLine = meta.modelName.empty() ? "Model: None loaded" : ("Model: " + meta.modelName);
        fonts_.drawText(FontRole::BodyBold, mdlLine, ix, iy, theme_.textPrimary);
        iy += 22.0f * s;

        std::string ramLine = "Process RAM: " + formatBytes(memSnap_.processRssBytes) +
                              " / " + formatBytes(memSnap_.systemTotalBytes);
        fonts_.drawText(FontRole::Small, ramLine, ix, iy, theme_.textSecondary);
        iy += 18.0f * s;

        if (meta.valid) {
            std::string archLine = "GGUF v" + std::to_string(meta.version) + " · " + meta.architecture +
                                   " · " + meta.quantizationLabel + " (" + formatBytes(meta.fileSizeBytes) + ")";
            fonts_.drawText(FontRole::Small, archLine, ix, iy, theme_.textMuted);
            iy += 18.0f * s;
        }
        fonts_.drawText(FontRole::Small, "Engine: " + engine_.backendName(), ix, iy, theme_.textMuted);
        iy += 18.0f * s;

        if (engineTelem_.kvTokensCapacity > 0) {
            char kvBuf[64];
            std::snprintf(kvBuf, sizeof(kvBuf), "KV Cache: %u / %u tokens",
                          engineTelem_.kvTokensUsed, engineTelem_.kvTokensCapacity);
            fonts_.drawText(FontRole::Small, kvBuf, ix, iy, theme_.textMuted);
            iy += 18.0f * s;
        }

        if (lastTokPerSec_ > 0.1f) {
            char spdBuf[48];
            std::snprintf(spdBuf, sizeof(spdBuf), "Speed: %.1f tok/s", lastTokPerSec_);
            fonts_.drawText(FontRole::Small, spdBuf, ix, iy, theme_.accent);
            iy += 18.0f * s;
        }
        iy += 6.0f * s;

        fonts_.drawText(FontRole::Small, "ACCENT COLOR", ix, iy, theme_.textMuted);
        iy += 18.0f * s;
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
        iy += swSize + 12.0f * s;

        if (domains_[activeDomainIdx_].icon == DomainIcon::Medical && iy + 34.0f * s < infoRect.y + infoRect.h) {
            fonts_.drawText(FontRole::Small, "Medical Disclaimer: Educational tool only.", ix, iy, theme_.textMuted);
            fonts_.drawText(FontRole::Small, "Not a substitute for clinical diagnosis.", ix, iy + 15.0f * s, theme_.textMuted);
        }
    } else {
        SDL_FRect docRect{pad, topBarH + pad, winW - pad * 2.0f, 155.0f * s};
        doctor_.render(renderer_, docRect, theme_, fonts_, s, domains_[activeDomainIdx_].icon);
    }

    // 3. Chat Viewport & Multiline Composer
    float rightX = compact ? pad : (pad + sidebarW + pad);
    float rightW = winW - rightX - pad;
    float composerH = 114.0f * s;
    float chatTop = compact ? (topBarH + pad + 170.0f * s) : (topBarH + pad);
    SDL_FRect chatRect{rightX, chatTop, rightW, std::max(140.0f, winH - chatTop - composerH - pad * 2.0f)};
    SDL_FRect compRect{rightX, chatRect.y + chatRect.h + pad * 0.7f, rightW, composerH};

    chat_.render(renderer_, chatRect, theme_, fonts_, s);
    composer_.render(renderer_, compRect, theme_, fonts_,
                     st == EngineState::Generating, st == EngineState::Ready, s);

    // 4. Dropdown overlays
    modelDropdown_.renderMenuOverlay(renderer_, modelDropdownRect_, theme_, fonts_, s);
    themeDropdown_.renderMenuOverlay(renderer_, themeDropdownRect_, theme_, fonts_, s);

    // 5. Settings overlay
    if (showSettings_) {
        renderSettingsOverlay(winW, winH);
    }

    // 6. Toast notification
    if (toastTimer_ > 0.0f && !toastText_.empty()) {
        float tw = 0.0f, th = 0.0f;
        fonts_.measureText(FontRole::Body, toastText_, tw, th);
        float boxW = std::min(winW - 40.0f, tw + 32.0f * s);
        float boxH = th + 16.0f * s;
        SDL_FRect toastRect{(winW - boxW) * 0.5f, topBarH + 14.0f * s, boxW, boxH};
        draw::fillRoundedRect(renderer_, toastRect, 10.0f * s, theme_.bgCard);
        draw::strokeRoundedRect(renderer_, toastRect, 10.0f * s, 1.4f, theme_.accent);
        fonts_.drawText(FontRole::Body, toastText_, toastRect.x + 16.0f * s, toastRect.y + 8.0f * s, theme_.textPrimary);
    }

    SDL_RenderPresent(renderer_);
}

void App::renderDomainHub(float winW, float winH) {
    float s = displayScale_;
    float pad = 28.0f * s;

    std::string title = "Choose Your Local AI Specialist";
    float tw = 0.0f, th = 0.0f;
    fonts_.measureText(FontRole::Title, title, tw, th);
    fonts_.drawText(FontRole::Title, title, (winW - tw) * 0.5f, 26.0f * s, theme_.textPrimary);

    std::string sub = "Select a domain room to auto-load its GGUF model (or download automatically if missing)";
    float sw = 0.0f, sh = 0.0f;
    fonts_.measureText(FontRole::Body, sub, sw, sh);
    fonts_.drawText(FontRole::Body, sub, (winW - sw) * 0.5f, 26.0f * s + th + 6.0f * s, theme_.textSecondary);

    float gridTop = 26.0f * s + th + sh + 26.0f * s;
    float gridH = std::max(260.0f * s, winH - gridTop - 52.0f * s);
    float gridW = std::min(winW - pad * 2.0f, 1080.0f * s);
    float gridX = (winW - gridW) * 0.5f;

    float gap = 18.0f * s;
    float cardW = (gridW - gap) * 0.5f;
    float cardH = (gridH - gap) * 0.5f;

    for (size_t i = 0; i < domains_.size() && i < 8; ++i) {
        const auto& dom = domains_[i];
        int col = static_cast<int>(i % 2);
        int row = static_cast<int>(i / 2);
        SDL_FRect card{
            gridX + col * (cardW + gap),
            gridTop + row * (cardH + gap),
            cardW,
            cardH
        };
        domainCardRects_[i] = card;

        bool hover = draw::pointInRect(mouseX_, mouseY_, card);
        SDL_Color cardBg = hover ? lerpColor(theme_.bgCard, dom.accent, 0.10f) : theme_.bgCard;
        SDL_Color cardBr = hover ? dom.accent : theme_.border;
        draw::fillRoundedRect(renderer_, card, 18.0f * s, cardBg);
        draw::strokeRoundedRect(renderer_, card, 18.0f * s, hover ? 2.0f : 1.0f, cardBr);

        draw::fillRoundedRect(renderer_, {card.x + 18.0f * s, card.y + 14.0f * s, 44.0f * s, 4.0f * s}, 2.0f * s, dom.accent);

        float ix = card.x + card.w - 46.0f * s;
        float iy = card.y + 42.0f * s;
        draw::fillCircle(renderer_, ix, iy, 22.0f * s, withAlpha(dom.accent, 34), 28);
        draw::strokeCircle(renderer_, ix, iy, 22.0f * s, 1.5f * s, withAlpha(dom.accent, 160), 28);
        if (dom.icon == DomainIcon::Medical) {
            draw::fillRoundedRect(renderer_, {ix - 9.0f * s, iy - 3.0f * s, 18.0f * s, 6.0f * s}, 2.0f * s, dom.accent);
            draw::fillRoundedRect(renderer_, {ix - 3.0f * s, iy - 9.0f * s, 6.0f * s, 18.0f * s}, 2.0f * s, dom.accent);
        } else if (dom.icon == DomainIcon::Math) {
            draw::strokeCircle(renderer_, ix, iy, 10.0f * s, 2.0f * s, dom.accent, 20);
            draw::fillCircle(renderer_, ix, iy, 3.5f * s, dom.accent, 12);
        } else if (dom.icon == DomainIcon::Physics) {
            draw::strokeArc(renderer_, ix, iy, 13.0f * s, 2.0f * s, 0.2f, 2.9f, dom.accent, 18);
            draw::strokeArc(renderer_, ix, iy, 13.0f * s, 2.0f * s, 3.3f, 6.0f, dom.accent, 18);
            draw::fillCircle(renderer_, ix, iy, 3.5f * s, dom.accent, 12);
        } else {
            draw::fillCircle(renderer_, ix - 5.0f * s, iy - 5.0f * s, 4.0f * s, dom.accent, 14);
            draw::fillCircle(renderer_, ix + 5.0f * s, iy + 5.0f * s, 4.0f * s, dom.accent, 14);
            draw::strokeCircle(renderer_, ix, iy, 12.0f * s, 1.8f * s, withAlpha(dom.accent, 180), 24);
        }

        fonts_.drawText(FontRole::Small, dom.badge, card.x + 18.0f * s, card.y + 26.0f * s, dom.accent);
        fonts_.drawText(FontRole::Heading, dom.title, card.x + 18.0f * s, card.y + 46.0f * s, theme_.textPrimary);

        auto descLines = fonts_.wrapText(FontRole::Body, dom.description, card.w - 36.0f * s);
        float dy = card.y + 78.0f * s;
        float lh = fonts_.lineHeight(FontRole::Body);
        for (size_t ln = 0; ln < descLines.size() && ln < 3; ++ln) {
            fonts_.drawText(FontRole::Body, descLines[ln].text, card.x + 18.0f * s, dy, theme_.textSecondary);
            dy += lh;
        }

        int mIdx = modelMgr_.findIndexByFilename(dom.modelFilename);
        bool found = (mIdx >= 0);
        bool resident = found && engine_.isSameModelLoaded(modelMgr_.models()[static_cast<size_t>(mIdx)].fullPath);
        std::string statusLbl = resident ? ("Resident in RAM · Instant Open (" + dom.modelFilename + ")")
                                         : (found ? ("Ready: " + dom.modelFilename)
                                                  : ("Click to Download: " + dom.modelFilename));
        SDL_Color stCol = resident ? dom.accent : (found ? theme_.statusOk : dom.accent);
        draw::fillCircle(renderer_, card.x + 24.0f * s, card.y + card.h - 24.0f * s, 4.5f * s, stCol, 14);
        fonts_.drawText(FontRole::Small, statusLbl, card.x + 36.0f * s, card.y + card.h - 31.0f * s, theme_.textMuted);
    }

    std::string foot = std::string("MedAI ") + kAppVersion + " · Extensible AI Hub: Add more domain profiles in src/core/AiDomain.hpp";
    float fw = 0.0f, fh = 0.0f;
    fonts_.measureText(FontRole::Small, foot, fw, fh);
    fonts_.drawText(FontRole::Small, foot, (winW - fw) * 0.5f, winH - 30.0f * s, theme_.textMuted);
}

void App::renderFullScreenLoading(float winW, float winH, float progress,
                                  const std::string& title, const std::string& sub) {
    float s = displayScale_;
    const auto& dom = domains_[activeDomainIdx_];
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
