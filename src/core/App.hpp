#pragma once

#include "ai/InferenceEngine.hpp"
#include "ai/ModelManager.hpp"
#include "core/AiDomain.hpp"
#include "core/Settings.hpp"
#include "core/SystemMonitor.hpp"
#include "core/Theme.hpp"
#include "ui/ChatWidget.hpp"
#include "ui/DoctorAvatar.hpp"
#include "ui/Dropdown.hpp"
#include "ui/SystemFont.hpp"
#include "ui/TextComposer.hpp"
#include <SDL3/SDL.h>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace medai {

class App {
public:
    bool init();
    void run();
    void shutdown();

private:
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Cursor* arrowCursor_ = nullptr;
    SDL_Cursor* handCursor_ = nullptr;
    SDL_Cursor* ibeamCursor_ = nullptr;

    bool running_ = false;
    float displayScale_ = 1.0f;
    std::string baseDir_;

    SettingsStore settingsStore_;
    AppSettings settings_;
    ThemePalette theme_;

    SystemFontManager fonts_;
    ModelManager modelMgr_;
    InferenceEngine engine_;

    DoctorAvatar doctor_;
    ChatWidget chat_;
    TextComposer composer_;
    Dropdown modelDropdown_;
    Dropdown themeDropdown_;

    MemorySnapshot memSnap_;
    EngineTelemetry engineTelem_;
    float memPollTimer_ = 0.0f;
    bool tokenPulse_ = false;

    std::string toastText_;
    float toastTimer_ = 0.0f;

    bool showSettings_ = false;
    int genChunks_ = 0;
    float genElapsed_ = 0.0f;
    float lastTokPerSec_ = 0.0f;
    std::mutex fileMutex_;
    std::string pendingFilePrompt_;

    std::atomic<bool> downloadingModel_{false};
    std::atomic<bool> cancelDownload_{false};
    std::atomic<bool> downloadFinished_{false};
    std::atomic<uint64_t> downloadedBytes_{0};
    bool downloadOk_ = false;
    std::string downloadTargetFilename_;
    std::thread downloadThread_;

    std::vector<AiDomainProfile> domains_;
    std::vector<ChatMessage> roomMessages_[4];
    int activeDomainIdx_ = 0;
    bool inHub_ = true;
    float animTime_ = 0.0f;

    // Cached layout hitboxes for top bar / sidebar controls
    SDL_FRect modelDropdownRect_{};
    SDL_FRect loadBtnRect_{};
    SDL_FRect refreshBtnRect_{};
    SDL_FRect themeDropdownRect_{};
    SDL_FRect clearBtnRect_{};
    SDL_FRect thinkBtnRect_{};
    SDL_FRect fileBtnRect_{};
    SDL_FRect exportBtnRect_{};
    SDL_FRect settingsBtnRect_{};
    SDL_FRect hubBtnRect_{};
    SDL_FRect cancelLoadBtnRect_{};
    SDL_FRect domainCardRects_[8]{};
    SDL_FRect accentSwatches_[6]{};
    float mouseX_ = -1.0f;
    float mouseY_ = -1.0f;

    void handleEvent(const SDL_Event& ev);
    void update(float dt);
    void render();

    void refreshModelList();
    void startModelDownload();
    void cancelActiveDownload();
    void selectDomain(int idx);
    void renderDomainHub(float winW, float winH);
    void renderFullScreenLoading(float winW, float winH, float progress, const std::string& title, const std::string& sub);
    void applyTheme(ThemeId id, int accentIdx);
    void loadSelectedModel();
    void sendUserQuestion(const std::string& question);
    void regenerateFromMessage(int msgIdx);
    void saveChatHistory();
    void exportCurrentChat();
    void openTextFileDialog();
    void renderSettingsOverlay(float winW, float winH);
    void showToast(const std::string& msg);
};

} // namespace medai
