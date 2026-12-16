#pragma once

#include "core/AiDomain.hpp"
#include "core/Theme.hpp"
#include "ui/SystemFont.hpp"
#include <SDL3/SDL.h>
#include <cstdint>
#include <string>
#include <vector>

namespace medai {

enum class ComposerAction {
    None = 0,
    SendMessage,
    StopGeneration,
    QuickPromptPathophysiology,
    QuickPromptSymptoms,
    QuickPromptReport,
    QuickPromptMcq
};

class TextComposer {
public:
    void setFocused(SDL_Window* window, bool focused);
    bool isFocused() const { return focused_; }

    const std::string& text() const { return text_; }
    void setText(const std::string& t);
    void clear();

    ComposerAction handleEvent(const SDL_Event& ev, SDL_Window* window,
                               const SDL_FRect& bounds, SystemFontManager& fonts,
                               bool isGenerating, float scale);

    void render(SDL_Renderer* renderer, const SDL_FRect& bounds,
                const ThemePalette& theme, SystemFontManager& fonts,
                bool isGenerating, bool modelReady, float scale);

    void setDomain(DomainIcon domain) { domain_ = domain; }
    bool isHoveringInteractive(float mx, float my) const;

private:
    DomainIcon domain_ = DomainIcon::Medical;
    std::string text_;
    uint64_t textVersion_ = 1;
    size_t cursor_ = 0;
    size_t selAnchor_ = 0;
    bool focused_ = false;
    bool draggingSelect_ = false;
    float blinkAccum_ = 0.0f;

    uint64_t cachedVersion_ = 0;
    float cachedWrapW_ = -1.0f;
    float cachedScale_ = -1.0f;
    std::vector<WrappedLine> cachedLines_;

    SDL_FRect inputRect_{};
    SDL_FRect sendBtn_{};
    SDL_FRect chipRects_[4]{};
    float lastMouseX_ = -1.0f;
    float lastMouseY_ = -1.0f;

    bool hasSelection() const { return cursor_ != selAnchor_; }
    void deleteSelection();
    void insertUtf8(const std::string& s);
    const std::vector<WrappedLine>& ensureWrappedLines(SystemFontManager& fonts, float wrapW, float scale);
    size_t hitTestPosition(float mx, float my, SystemFontManager& fonts, float scale);
};

} // namespace medai
