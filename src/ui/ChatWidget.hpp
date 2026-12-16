#pragma once

#include "core/TextFormat.hpp"
#include "core/Theme.hpp"
#include "ui/SystemFont.hpp"
#include <SDL3/SDL.h>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace medai {

struct ChatMessage {
    bool isUser = false;
    std::string text;
    std::string modelName;
    std::string timestamp;
    bool streaming = false;
};

struct ChatAction {
    enum class Type {
        None = 0,
        CopyFullMessage,
        CopyParagraph,
        CopyCodeBlock,
        CopySelection,
        RegenerateFromMessage
    };
    Type type = Type::None;
    int messageIndex = -1;
    std::string payload;
};

class ChatWidget {
public:
    void setMessages(std::vector<ChatMessage> msgs);
    void setDomainLabels(const std::string& userTag, const std::string& aiTag,
                         const std::string& emptyTitle, bool showMedicalDisclaimer = true);
    void appendMessage(ChatMessage msg);
    void appendTokenToLast(const std::string& chunk);
    void finishStreamingLast();

    const std::vector<ChatMessage>& messages() const { return messages_; }
    void clearMessages();
    void scrollToBottom();

    void setSearchQuery(const std::string& query);
    const std::string& searchQuery() const { return searchQuery_; }
    int visibleMatchCount() const { return visibleMatches_; }

    ChatAction handleEvent(const SDL_Event& ev, const SDL_FRect& bounds,
                           SystemFontManager& fonts, float scale);
    void render(SDL_Renderer* renderer, const SDL_FRect& bounds,
                const ThemePalette& theme, SystemFontManager& fonts, float scale);

    bool hasSelection() const;
    std::string selectedText() const;
    bool isHoveringInteractive(float mx, float my) const;

private:
    struct CachedLayout {
        uint64_t version = 0;
        float cachedContentW = -1.0f;
        float cachedScale = -1.0f;
        std::string cleanText;
        std::vector<RichBlock> blocks;
        std::vector<std::vector<WrappedLine>> blockLines;
        float bubbleW = 0.0f;
        float bubbleH = 0.0f;
    };

    struct BlockCopyHitbox {
        int msgIdx = -1;
        bool isCode = false;
        size_t startByte = 0;
        size_t endByte = 0;
        SDL_FRect copyBtn{};
    };

    struct LineHitbox {
        int msgIdx = -1;
        FontRole role = FontRole::Body;
        size_t startByte = 0;
        size_t endByte = 0;
        const std::string* textPtr = nullptr;
        SDL_FRect rect{};
    };

    struct MessageButtonHitbox {
        int msgIdx = -1;
        SDL_FRect copyBtn{};
        SDL_FRect regenBtn{};
    };

    std::vector<ChatMessage> messages_;
    std::vector<uint64_t> msgVersions_;
    std::vector<CachedLayout> layoutCache_;

    std::vector<LineHitbox> lineHits_;
    std::vector<BlockCopyHitbox> blockHits_;
    std::vector<MessageButtonHitbox> msgHits_;

    std::string searchQuery_;
    int visibleMatches_ = 0;

    float scrollY_ = 0.0f;
    float maxScroll_ = 0.0f;
    bool stickToBottom_ = true;

    bool draggingScrollbar_ = false;
    float scrollDragOffset_ = 0.0f;
    SDL_FRect thumbRect_{};
    SDL_FRect trackRect_{};

    // Selection state (byte offsets into layoutCache_[selMsgIdx_].cleanText)
    bool selectingText_ = false;
    int selMsgIdx_ = -1;
    size_t selAnchorByte_ = 0;
    size_t selCaretByte_ = 0;

    float lastMouseX_ = -1.0f;
    float lastMouseY_ = -1.0f;

    std::string userTag_ = "MEDICAL QUESTION";
    std::string aiTag_ = "AI MEDICAL EXPLANATION";
    std::string emptyTitle_ = "Your Local Medical AI Assistant";
    bool showMedicalDisclaimer_ = true;

    bool hitTestMessageByte(float x, float y, SystemFontManager& fonts, int& outMsg, size_t& outByte);
};

} // namespace medai
