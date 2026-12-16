#include "ui/TextComposer.hpp"
#include "ui/DrawPrimitives.hpp"
#include <algorithm>
#include <cmath>

namespace medai {

void TextComposer::setFocused(SDL_Window* window, bool focused) {
    if (focused_ == focused) return;
    focused_ = focused;
    if (focused_) {
        SDL_StartTextInput(window);
        SDL_Rect r{
            static_cast<int>(inputRect_.x), static_cast<int>(inputRect_.y),
            std::max(1, static_cast<int>(inputRect_.w)), std::max(1, static_cast<int>(inputRect_.h))
        };
        SDL_SetTextInputArea(window, &r, 0);
    } else {
        SDL_StopTextInput(window);
    }
}

void TextComposer::setText(const std::string& t) {
    text_ = sanitizeDisplayText(t);
    ++textVersion_;
    cursor_ = selAnchor_ = text_.size();
}

void TextComposer::clear() {
    text_.clear();
    ++textVersion_;
    cursor_ = selAnchor_ = 0;
}

void TextComposer::deleteSelection() {
    if (!hasSelection()) return;
    size_t a = std::min(cursor_, selAnchor_);
    size_t b = std::max(cursor_, selAnchor_);
    text_.erase(a, b - a);
    ++textVersion_;
    cursor_ = selAnchor_ = a;
}

void TextComposer::insertUtf8(const std::string& s) {
    if (s.empty()) return;
    std::string clean = sanitizeDisplayText(s);
    if (clean.empty()) return;
    deleteSelection();
    text_.insert(cursor_, clean);
    ++textVersion_;
    cursor_ += clean.size();
    selAnchor_ = cursor_;
    blinkAccum_ = 0.0f;
}

const std::vector<WrappedLine>& TextComposer::ensureWrappedLines(SystemFontManager& fonts, float wrapW, float scale) {
    if (cachedVersion_ != textVersion_ || std::abs(cachedWrapW_ - wrapW) > 0.5f || std::abs(cachedScale_ - scale) > 0.01f) {
        cachedVersion_ = textVersion_;
        cachedWrapW_ = wrapW;
        cachedScale_ = scale;
        cachedLines_ = fonts.wrapText(FontRole::Body, text_, wrapW);
    }
    return cachedLines_;
}

size_t TextComposer::hitTestPosition(float mx, float my, SystemFontManager& fonts, float scale) {
    float padX = 12.0f * scale;
    float padY = 10.0f * scale;
    float lineH = fonts.lineHeight(FontRole::Body);
    const auto& lines = ensureWrappedLines(fonts, std::max(60.0f, inputRect_.w - padX * 2.0f), scale);
    if (lines.empty()) return 0;

    int row = static_cast<int>(std::floor((my - (inputRect_.y + padY)) / lineH));
    row = std::clamp(row, 0, static_cast<int>(lines.size()) - 1);
    const auto& ln = lines[row];
    size_t local = fonts.hitTestCharOffset(FontRole::Body, ln.text, mx - (inputRect_.x + padX));
    return ln.startByte + local;
}

bool TextComposer::isHoveringInteractive(float mx, float my) const {
    if (draw::pointInRect(mx, my, sendBtn_)) return true;
    for (const auto& c : chipRects_) {
        if (draw::pointInRect(mx, my, c)) return true;
    }
    return false;
}

ComposerAction TextComposer::handleEvent(const SDL_Event& ev, SDL_Window* window,
                                         const SDL_FRect& bounds, SystemFontManager& fonts,
                                         bool isGenerating, float scale) {
    (void)bounds;
    if (ev.type == SDL_EVENT_MOUSE_MOTION) {
        lastMouseX_ = ev.motion.x;
        lastMouseY_ = ev.motion.y;
        if (draggingSelect_ && focused_) {
            cursor_ = hitTestPosition(ev.motion.x, ev.motion.y, fonts, scale);
        }
        return ComposerAction::None;
    }

    if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_RIGHT) {
        float mx = ev.button.x, my = ev.button.y;
        if (draw::pointInRect(mx, my, inputRect_)) {
            setFocused(window, true);
            if (hasSelection()) {
                size_t a = std::min(cursor_, selAnchor_);
                size_t b = std::max(cursor_, selAnchor_);
                SDL_SetClipboardText(text_.substr(a, b - a).c_str());
            } else {
                char* clip = SDL_GetClipboardText();
                if (clip) {
                    insertUtf8(clip);
                    SDL_free(clip);
                }
            }
        }
        return ComposerAction::None;
    }

    if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) {
        float mx = ev.button.x, my = ev.button.y;

        if (draw::pointInRect(mx, my, sendBtn_)) {
            return isGenerating ? ComposerAction::StopGeneration : ComposerAction::SendMessage;
        }

        const ComposerAction chipActs[4] = {
            ComposerAction::QuickPromptPathophysiology,
            ComposerAction::QuickPromptSymptoms,
            ComposerAction::QuickPromptReport,
            ComposerAction::QuickPromptMcq
        };
        for (int i = 0; i < 4; ++i) {
            if (draw::pointInRect(mx, my, chipRects_[i])) {
                setFocused(window, true);
                return chipActs[i];
            }
        }

        if (draw::pointInRect(mx, my, inputRect_)) {
            setFocused(window, true);
            draggingSelect_ = true;
            cursor_ = hitTestPosition(mx, my, fonts, scale);
            selAnchor_ = cursor_;
            blinkAccum_ = 0.0f;
        } else {
            setFocused(window, false);
        }
        return ComposerAction::None;
    }

    if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT) {
        draggingSelect_ = false;
    }

    if (!focused_) return ComposerAction::None;

    if (ev.type == SDL_EVENT_TEXT_INPUT) {
        if (ev.text.text) insertUtf8(ev.text.text);
        return ComposerAction::None;
    }

    if (ev.type == SDL_EVENT_KEY_DOWN) {
        SDL_Keymod mod = ev.key.mod;
        bool ctrl = (mod & SDL_KMOD_CTRL) || (mod & SDL_KMOD_GUI);
        bool shift = (mod & SDL_KMOD_SHIFT);

        if (ctrl && ev.key.key == SDLK_V) {
            char* clip = SDL_GetClipboardText();
            if (clip) {
                insertUtf8(clip);
                SDL_free(clip);
            }
            return ComposerAction::None;
        }
        if (ctrl && ev.key.key == SDLK_C) {
            if (hasSelection()) {
                size_t a = std::min(cursor_, selAnchor_);
                size_t b = std::max(cursor_, selAnchor_);
                SDL_SetClipboardText(text_.substr(a, b - a).c_str());
            }
            return ComposerAction::None;
        }
        if (ctrl && ev.key.key == SDLK_X) {
            if (hasSelection()) {
                size_t a = std::min(cursor_, selAnchor_);
                size_t b = std::max(cursor_, selAnchor_);
                SDL_SetClipboardText(text_.substr(a, b - a).c_str());
                deleteSelection();
            }
            return ComposerAction::None;
        }
        if (ctrl && ev.key.key == SDLK_A) {
            selAnchor_ = 0;
            cursor_ = text_.size();
            return ComposerAction::None;
        }

        switch (ev.key.key) {
            case SDLK_BACKSPACE:
                if (hasSelection()) {
                    deleteSelection();
                } else if (cursor_ > 0) {
                    size_t prev = utf8Prev(text_, cursor_);
                    text_.erase(prev, cursor_ - prev);
                    ++textVersion_;
                    cursor_ = selAnchor_ = prev;
                }
                break;

            case SDLK_DELETE:
                if (hasSelection()) {
                    deleteSelection();
                } else if (cursor_ < text_.size()) {
                    size_t next = utf8Next(text_, cursor_);
                    text_.erase(cursor_, next - cursor_);
                    ++textVersion_;
                }
                break;

            case SDLK_LEFT:
                cursor_ = utf8Prev(text_, cursor_);
                if (!shift) selAnchor_ = cursor_;
                break;

            case SDLK_RIGHT:
                cursor_ = utf8Next(text_, cursor_);
                if (!shift) selAnchor_ = cursor_;
                break;

            case SDLK_HOME:
                cursor_ = 0;
                if (!shift) selAnchor_ = cursor_;
                break;

            case SDLK_END:
                cursor_ = text_.size();
                if (!shift) selAnchor_ = cursor_;
                break;

            case SDLK_RETURN:
            case SDLK_KP_ENTER:
                if (shift) {
                    insertUtf8("\n");
                } else {
                    return isGenerating ? ComposerAction::None : ComposerAction::SendMessage;
                }
                break;

            default:
                break;
        }
        blinkAccum_ = 0.0f;
    }

    return ComposerAction::None;
}

void TextComposer::render(SDL_Renderer* r, const SDL_FRect& bounds,
                          const ThemePalette& theme, SystemFontManager& fonts,
                          bool isGenerating, bool modelReady, float scale) {
    blinkAccum_ += 0.016f;

    const char* chipLabels[4] = {"+ Pathophysiology", "+ Symptoms", "+ Structured Report", "+ MCQ Practice"};
    if (domain_ == DomainIcon::Math) {
        chipLabels[0] = "+ Step-by-Step Proof";
        chipLabels[1] = "+ Solve Equation";
        chipLabels[2] = "+ Intuition";
        chipLabels[3] = "+ Practice Problem";
    } else if (domain_ == DomainIcon::Physics) {
        chipLabels[0] = "+ Derivation";
        chipLabels[1] = "+ Physical Laws";
        chipLabels[2] = "+ Units Check";
        chipLabels[3] = "+ Thought Experiment";
    } else if (domain_ == DomainIcon::MegaScience) {
        chipLabels[0] = "+ Lab Summary";
        chipLabels[1] = "+ Mechanism";
        chipLabels[2] = "+ Compare Concepts";
        chipLabels[3] = "+ Research Notes";
    } else if (domain_ == DomainIcon::Code) {
        chipLabels[0] = "+ Code Review";
        chipLabels[1] = "+ Fix Bug";
        chipLabels[2] = "+ Optimize";
        chipLabels[3] = "+ Architecture";
    } else if (domain_ == DomainIcon::Neural) {
        chipLabels[0] = "+ Deep Analysis";
        chipLabels[1] = "+ Summarize";
        chipLabels[2] = "+ Step-by-Step";
        chipLabels[3] = "+ Brainstorm";
    }
    float chipX = bounds.x;
    float chipY = bounds.y;
    float chipH = 26.0f * scale;
    for (int i = 0; i < 4; ++i) {
        float tw = 0.0f, th = 0.0f;
        fonts.measureText(FontRole::Small, chipLabels[i], tw, th);
        float cw = tw + 18.0f * scale;
        if (chipX + cw > bounds.x + bounds.w) {
            chipRects_[i] = {};
            continue;
        }
        chipRects_[i] = {chipX, chipY, cw, chipH};
        bool hover = draw::pointInRect(lastMouseX_, lastMouseY_, chipRects_[i]);
        draw::fillRoundedRect(r, chipRects_[i], 13.0f * scale, hover ? theme.bgHover : theme.bgCard);
        draw::strokeRoundedRect(r, chipRects_[i], 13.0f * scale, 1.0f, theme.border);
        fonts.drawText(FontRole::Small, chipLabels[i], chipX + 9.0f * scale,
                       chipY + (chipH - th) * 0.5f, theme.textSecondary);
        chipX += cw + 8.0f * scale;
    }

    float boxTop = bounds.y + chipH + 8.0f * scale;
    float boxH = std::max(54.0f * scale, bounds.y + bounds.h - boxTop);
    float btnW = 104.0f * scale;
    inputRect_ = {bounds.x, boxTop, std::max(140.0f, bounds.w - btnW - 10.0f * scale), boxH};
    sendBtn_   = {inputRect_.x + inputRect_.w + 10.0f * scale, boxTop, btnW, boxH};

    draw::fillRoundedRect(r, inputRect_, 12.0f * scale, theme.bgInput);
    draw::strokeRoundedRect(r, inputRect_, 12.0f * scale, focused_ ? 1.6f : 1.0f,
                            focused_ ? theme.accent : theme.border);

    SDL_Rect clip{
        static_cast<int>(inputRect_.x + 4), static_cast<int>(inputRect_.y + 4),
        std::max(1, static_cast<int>(inputRect_.w - 8)), std::max(1, static_cast<int>(inputRect_.h - 8))
    };
    SDL_SetRenderClipRect(r, &clip);

    float padX = 12.0f * scale;
    float padY = 10.0f * scale;
    float lineH = fonts.lineHeight(FontRole::Body);

    if (text_.empty()) {
        std::string placeholder = modelReady
            ? "Ask your question... (Right-click or Ctrl+V to paste, Shift+Enter for newline)"
            : "Load a local .gguf model above to start Q&A...";
        fonts.drawText(FontRole::Body, placeholder, inputRect_.x + padX, inputRect_.y + padY, theme.textMuted);
    }

    const auto& lines = ensureWrappedLines(fonts, std::max(60.0f, inputRect_.w - padX * 2.0f), scale);
    float ly = inputRect_.y + padY;
    size_t selA = std::min(cursor_, selAnchor_);
    size_t selB = std::max(cursor_, selAnchor_);

    for (const auto& ln : lines) {
        if (hasSelection()) {
            size_t ovA = std::max(selA, ln.startByte);
            size_t ovB = std::min(selB, ln.endByte);
            if (ovB > ovA && !ln.text.empty()) {
                float x0 = 0.0f, x1 = 0.0f, dh = 0.0f;
                size_t relA = std::min(ovA - ln.startByte, ln.text.size());
                size_t relB = std::min(ovB - ln.startByte, ln.text.size());
                fonts.measureSlice(FontRole::Body, ln.text.data(), relA, x0, dh);
                fonts.measureSlice(FontRole::Body, ln.text.data(), relB, x1, dh);
                draw::fillRoundedRect(r, {inputRect_.x + padX + x0, ly, std::max(4.0f, x1 - x0), lineH},
                                      3.0f, theme.selectionBg);
            }
        }
        fonts.drawText(FontRole::Body, ln.text, inputRect_.x + padX, ly, theme.textPrimary);

        if (focused_ && cursor_ >= ln.startByte && cursor_ <= ln.endByte) {
            if (std::fmod(blinkAccum_, 1.0f) < 0.6f) {
                float cx = 0.0f, ch = 0.0f;
                size_t relC = std::min(cursor_ - ln.startByte, ln.text.size());
                fonts.measureSlice(FontRole::Body, ln.text.data(), relC, cx, ch);
                draw::fillRect(r, {inputRect_.x + padX + cx, ly + 2.0f, 2.0f, lineH - 4.0f}, theme.accent);
            }
        }
        ly += lineH;
    }

    SDL_SetRenderClipRect(r, nullptr);

    bool hoverSend = draw::pointInRect(lastMouseX_, lastMouseY_, sendBtn_);
    SDL_Color btnBg = isGenerating ? theme.statusErr
                                   : (modelReady ? theme.accent : theme.bgCard);
    if (hoverSend) btnBg = lerpColor(btnBg, SDL_Color{255, 255, 255, 255}, 0.12f);

    draw::fillRoundedRect(r, sendBtn_, 12.0f * scale, btnBg);
    if (!modelReady && !isGenerating) {
        draw::strokeRoundedRect(r, sendBtn_, 12.0f * scale, 1.0f, theme.border);
    }

    const char* btnLabel = isGenerating ? "Stop" : "Send";
    SDL_Color btnTxt = (isGenerating || modelReady) ? theme.textOnAccent : theme.textMuted;
    float bw = 0.0f, bh = 0.0f;
    fonts.measureText(FontRole::BodyBold, btnLabel, bw, bh);
    fonts.drawText(FontRole::BodyBold, btnLabel,
                   sendBtn_.x + (sendBtn_.w - bw) * 0.5f,
                   sendBtn_.y + (sendBtn_.h - bh) * 0.5f,
                   btnTxt);
}

} // namespace medai
