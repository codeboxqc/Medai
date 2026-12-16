#pragma once

#include "core/Theme.hpp"
#include "ui/SystemFont.hpp"
#include <SDL3/SDL.h>
#include <string>
#include <vector>

namespace medai {

struct DropdownItem {
    std::string label;
    std::string sublabel;
};

class Dropdown {
public:
    void setItems(std::vector<DropdownItem> items);
    void setSelectedIndex(int idx);
    int selectedIndex() const { return selectedIndex_; }
    bool isOpen() const { return open_; }
    void close() { open_ = false; }

    // Returns >= 0 if user picked an item
    int handleEvent(const SDL_Event& ev, const SDL_FRect& anchorRect, float scale);
    void renderAnchor(SDL_Renderer* r, const SDL_FRect& anchorRect,
                      const std::string& emptyText, const ThemePalette& theme,
                      SystemFontManager& fonts, float scale);
    void renderMenuOverlay(SDL_Renderer* r, const SDL_FRect& anchorRect,
                           const ThemePalette& theme, SystemFontManager& fonts, float scale);

    bool containsPoint(float x, float y, const SDL_FRect& anchorRect, float scale) const;

private:
    std::vector<DropdownItem> items_;
    int selectedIndex_ = -1;
    bool open_ = false;
    float mouseX_ = -1.0f;
    float mouseY_ = -1.0f;

    SDL_FRect menuRect(const SDL_FRect& anchorRect, float scale) const;
};

} // namespace medai
