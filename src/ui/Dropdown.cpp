#include "ui/Dropdown.hpp"
#include "ui/DrawPrimitives.hpp"
#include <algorithm>

namespace medai {

void Dropdown::setItems(std::vector<DropdownItem> items) {
    items_ = std::move(items);
    if (selectedIndex_ >= static_cast<int>(items_.size())) {
        selectedIndex_ = items_.empty() ? -1 : 0;
    }
}

void Dropdown::setSelectedIndex(int idx) {
    if (idx >= -1 && idx < static_cast<int>(items_.size())) {
        selectedIndex_ = idx;
    }
}

SDL_FRect Dropdown::menuRect(const SDL_FRect& anchorRect, float scale) const {
    float rowH = 38.0f * scale;
    int visible = std::max(1, std::min<int>(static_cast<int>(items_.size()), 7));
    return SDL_FRect{anchorRect.x, anchorRect.y + anchorRect.h + 4.0f * scale,
                     anchorRect.w, rowH * visible + 8.0f * scale};
}

bool Dropdown::containsPoint(float x, float y, const SDL_FRect& anchorRect, float scale) const {
    if (draw::pointInRect(x, y, anchorRect)) return true;
    if (open_ && draw::pointInRect(x, y, menuRect(anchorRect, scale))) return true;
    return false;
}

int Dropdown::handleEvent(const SDL_Event& ev, const SDL_FRect& anchorRect, float scale) {
    if (ev.type == SDL_EVENT_MOUSE_MOTION) {
        mouseX_ = ev.motion.x;
        mouseY_ = ev.motion.y;
        return -1;
    }

    if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) {
        float mx = ev.button.x, my = ev.button.y;
        if (draw::pointInRect(mx, my, anchorRect)) {
            open_ = !open_;
            return -1;
        }
        if (open_) {
            SDL_FRect mrect = menuRect(anchorRect, scale);
            if (draw::pointInRect(mx, my, mrect) && !items_.empty()) {
                float rowH = 38.0f * scale;
                int row = static_cast<int>((my - mrect.y - 4.0f * scale) / rowH);
                open_ = false;
                if (row >= 0 && row < static_cast<int>(items_.size())) {
                    selectedIndex_ = row;
                    return row;
                }
            }
            open_ = false;
        }
    }
    return -1;
}

void Dropdown::renderAnchor(SDL_Renderer* r, const SDL_FRect& anchorRect,
                            const std::string& emptyText, const ThemePalette& theme,
                            SystemFontManager& fonts, float scale) {
    bool hover = draw::pointInRect(mouseX_, mouseY_, anchorRect);
    draw::fillRoundedRect(r, anchorRect, 10.0f * scale, hover ? theme.bgHover : theme.bgInput);
    draw::strokeRoundedRect(r, anchorRect, 10.0f * scale, 1.0f, open_ ? theme.accent : theme.border);

    std::string text = (selectedIndex_ >= 0 && selectedIndex_ < static_cast<int>(items_.size()))
        ? items_[selectedIndex_].label
        : emptyText;

    float tw = 0.0f, th = 0.0f;
    fonts.measureText(FontRole::Body, text, tw, th);

    SDL_Rect clip{
        static_cast<int>(anchorRect.x + 8), static_cast<int>(anchorRect.y),
        std::max(1, static_cast<int>(anchorRect.w - 30 * scale)), std::max(1, static_cast<int>(anchorRect.h))
    };
    SDL_SetRenderClipRect(r, &clip);
    fonts.drawText(FontRole::Body, text, anchorRect.x + 12.0f * scale,
                   anchorRect.y + (anchorRect.h - th) * 0.5f,
                   items_.empty() ? theme.textMuted : theme.textPrimary);
    SDL_SetRenderClipRect(r, nullptr);

    // Chevron
    float cx = anchorRect.x + anchorRect.w - 16.0f * scale;
    float cy = anchorRect.y + anchorRect.h * 0.5f;
    fonts.drawText(FontRole::Small, open_ ? "^" : "v", cx, cy - 7.0f * scale, theme.textSecondary);
}

void Dropdown::renderMenuOverlay(SDL_Renderer* r, const SDL_FRect& anchorRect,
                                 const ThemePalette& theme, SystemFontManager& fonts, float scale) {
    if (!open_) return;
    SDL_FRect mrect = menuRect(anchorRect, scale);
    draw::fillRoundedRect(r, mrect, 10.0f * scale, theme.bgSecondary);
    draw::strokeRoundedRect(r, mrect, 10.0f * scale, 1.2f, theme.borderStrong);

    if (items_.empty()) {
        fonts.drawText(FontRole::Small, "No .gguf files found in /models/",
                       mrect.x + 12.0f * scale, mrect.y + 12.0f * scale, theme.textMuted);
        return;
    }

    float rowH = 38.0f * scale;
    int maxShow = std::min<int>(static_cast<int>(items_.size()), 7);
    for (int i = 0; i < maxShow; ++i) {
        SDL_FRect rowR{mrect.x + 4.0f * scale, mrect.y + 4.0f * scale + i * rowH,
                       mrect.w - 8.0f * scale, rowH - 2.0f * scale};
        bool hover = draw::pointInRect(mouseX_, mouseY_, rowR);
        if (hover || i == selectedIndex_) {
            draw::fillRoundedRect(r, rowR, 7.0f * scale,
                                  hover ? theme.bgHover : theme.accentSoft);
        }
        fonts.drawText(FontRole::Body, items_[i].label, rowR.x + 10.0f * scale, rowR.y + 3.0f * scale,
                       i == selectedIndex_ ? theme.accent : theme.textPrimary);
        if (!items_[i].sublabel.empty()) {
            fonts.drawText(FontRole::Small, items_[i].sublabel, rowR.x + 10.0f * scale,
                           rowR.y + 20.0f * scale, theme.textMuted);
        }
    }
}

} // namespace medai
