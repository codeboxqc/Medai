#pragma once

#include <SDL3/SDL.h>
#include <array>
#include <string>

namespace medai {

enum class ThemeId {
    Graphite = 0,
    MedicalBlue,
    MedicalGreen,
    VioletAI,
    ClinicalLight,
    Count
};

struct AccentPreset {
    const char* name;
    SDL_Color primary;
    SDL_Color soft;
};

struct ThemePalette {
    ThemeId id;
    std::string name;
    bool isLight = false;

    SDL_Color bgPrimary;
    SDL_Color bgSecondary;
    SDL_Color bgCard;
    SDL_Color bgUserBubble;
    SDL_Color bgAiBubble;
    SDL_Color bgInput;
    SDL_Color bgHover;
    SDL_Color border;
    SDL_Color borderStrong;

    SDL_Color textPrimary;
    SDL_Color textSecondary;
    SDL_Color textMuted;

    SDL_Color accent;
    SDL_Color accentSoft;
    SDL_Color textOnAccent;

    SDL_Color statusOk;
    SDL_Color statusWarn;
    SDL_Color statusErr;
    SDL_Color selectionBg;
};

inline SDL_Color withAlpha(SDL_Color c, Uint8 a) {
    return SDL_Color{c.r, c.g, c.b, a};
}

inline SDL_FColor toFColor(SDL_Color c, float alphaMul = 1.0f) {
    return SDL_FColor{
        c.r / 255.0f,
        c.g / 255.0f,
        c.b / 255.0f,
        (c.a / 255.0f) * alphaMul
    };
}

inline SDL_Color lerpColor(SDL_Color a, SDL_Color b, float t) {
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return SDL_Color{
        static_cast<Uint8>(a.r + (b.r - a.r) * t),
        static_cast<Uint8>(a.g + (b.g - a.g) * t),
        static_cast<Uint8>(a.b + (b.b - a.b) * t),
        static_cast<Uint8>(a.a + (b.a - a.a) * t)
    };
}

const std::array<AccentPreset, 6>& getAccentPresets();
ThemePalette buildTheme(ThemeId id, int accentIndex);
ThemeId themeIdFromName(const std::string& name);
const char* themeName(ThemeId id);

} // namespace medai
