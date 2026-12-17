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
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace medai {

struct ChatThreadState {
    std::string id;
    std::string title;
    std::string updatedAt;
    std::vector<ChatMessage> messages;
};

struct RoomWorkspace {
    std::vector<ChatThreadState> threads;
    int activeThreadIdx = 0;
    int nextThreadCounter = 2;
};

struct RoomBuilderForm {
    int editingDomainIdx = -1; // -1 = creating new room, >= 0 = editing existing custom room
    int activeField = 0;       // 0..5
    std::array<std::string, 6> fields; // 0:Title, 1:Badge, 2:Desc, 3:ModelFile, 4:DownloadUrl, 5:SysPrompt
    int accentIdx = 0;
    DomainIcon icon = DomainIcon::Code;
};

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
    HardwareReport hwReport_;
    GgufFitPlan activeFitPlan_;
    std::string activeFitPath_;
    float memPollTimer_ = 0.0f;
    bool tokenPulse_ = false;

    std::string toastText_;
    float toastTimer_ = 0.0f;

    // Overlays & modals
    bool showSettings_ = false;
    bool showHwInspector_ = false;
    bool showRoomBuilder_ = false;
    bool showThreadsPopup_ = false;
    bool searchFocused_ = false;
    bool dragHovering_ = false;
    std::string searchQuery_;
    RoomBuilderForm builder_;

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
    std::vector<RoomWorkspace> rooms_;
    int activeDomainIdx_ = 0;
    bool inHub_ = true;
    float hubScrollY_ = 0.0f;
    float hubMaxScroll_ = 0.0f;
    float animTime_ = 0.0f;

    // Cached layout hitboxes for top bar / hub / toolbar / modals
    struct HubCardHit {
        int domainIdx = -1; // -1 means "+ New Specialist" builder card
        SDL_FRect card{};
        SDL_FRect editBtn{};
        SDL_FRect deleteBtn{};
    };
    std::vector<HubCardHit> hubCardHits_;
    SDL_FRect hubNewRoomBtnRect_{};
    SDL_FRect hubHwBtnRect_{};

    SDL_FRect modelDropdownRect_{};
    SDL_FRect loadBtnRect_{};
    SDL_FRect refreshBtnRect_{};
    SDL_FRect themeDropdownRect_{};
    SDL_FRect clearBtnRect_{};
    SDL_FRect thinkBtnRect_{};
    SDL_FRect fileBtnRect_{};
    SDL_FRect exportBtnRect_{};
    SDL_FRect settingsBtnRect_{};
    SDL_FRect promptBtnRect_{};
    SDL_FRect hwBtnRect_{};
    SDL_FRect hubBtnRect_{};
    SDL_FRect cancelLoadBtnRect_{};
    SDL_FRect accentSwatches_[6]{};

    // Chat room toolbar hitboxes (Multi-chat threads + KV checkpoints + Ctrl+F search)
    SDL_FRect threadsBtnRect_{};
    SDL_FRect newThreadBtnRect_{};
    SDL_FRect saveKvBtnRect_{};
    SDL_FRect loadKvBtnRect_{};
    SDL_FRect searchBoxRect_{};
    SDL_FRect searchClearBtnRect_{};

    struct ThreadRowHit {
        int threadIdx = -1;
        SDL_FRect rowRect{};
        SDL_FRect delRect{};
    };
    std::vector<ThreadRowHit> threadRowHits_;
    SDL_FRect threadsPopupRect_{};

    // Room Builder modal hitboxes
    SDL_FRect builderBoxRect_{};
    SDL_FRect builderFieldRects_[6]{};
    SDL_FRect builderPickModelBtn_{};
    SDL_FRect builderBrowseGgufBtn_{};
    SDL_FRect builderAccentRects_[6]{};
    SDL_FRect builderIconRects_[6]{};
    SDL_FRect builderSaveBtn_{};
    SDL_FRect builderCancelBtn_{};
    SDL_FRect builderDeleteBtn_{};
    SDL_FRect builderPromptClearBtn_{};
    SDL_FRect builderPromptCopyBtn_{};
    SDL_FRect builderPromptPasteBtn_{};

    float mouseX_ = -1.0f;
    float mouseY_ = -1.0f;

    void handleEvent(const SDL_Event& ev);
    void update(float dt);
    void render();

    void refreshModelList();
    void refreshFitPlan();
    void startModelDownload();
    void cancelActiveDownload();
    void selectDomain(int idx);
    void applyDomainUiBranding(const AiDomainProfile& dom);

    // Multi-thread & KV checkpoint helpers
    void syncActiveChatToRoom();
    void loadActiveThreadIntoChat();
    void createNewThreadInActiveRoom();
    void switchThreadInActiveRoom(int threadIdx);
    void deleteThreadInActiveRoom(int threadIdx);
    void saveActiveKvCheckpoint();
    void restoreActiveKvCheckpoint();

    // Custom AI Room Builder helpers
    void openRoomBuilder(int editDomainIdx = -1);
    void saveRoomFromBuilder();
    void deleteCustomDomain(int domainIdx);
    bool handleRoomBuilderEvent(const SDL_Event& ev);

    // Drag & drop / File loading
    void handleDroppedFile(const std::string& path);
    void ingestTextFileToChat(const std::string& path);

    void renderDomainHub(float winW, float winH);
    void renderFullScreenLoading(float winW, float winH, float progress, const std::string& title, const std::string& sub);
    void renderSettingsOverlay(float winW, float winH);
    void renderHwInspectorOverlay(float winW, float winH);
    void renderRoomBuilderOverlay(float winW, float winH);
    void renderThreadsPopup(float scale);

    void applyTheme(ThemeId id, int accentIdx);
    void loadSelectedModel();
    void sendUserQuestion(const std::string& question);
    void regenerateFromMessage(int msgIdx);
    void saveChatHistory();
    void exportCurrentChat();
    void openTextFileDialog();
    void showToast(const std::string& msg);
};

} // namespace medai
