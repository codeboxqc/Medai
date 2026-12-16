#include "core/Theme.hpp"

namespace medai {

const std::array<AccentPreset, 6>& getAccentPresets() {
    static const std::array<AccentPreset, 6> presets = {{
        {"Medical Cyan",   SDL_Color{ 56, 189, 248, 255}, SDL_Color{ 56, 189, 248,  44}},
        {"Emerald Pulse",  SDL_Color{ 16, 185, 129, 255}, SDL_Color{ 16, 185, 129,  44}},
        {"Neural Violet",  SDL_Color{139,  92, 246, 255}, SDL_Color{139,  92, 246,  44}},
        {"Cobalt Blue",    SDL_Color{ 59, 130, 246, 255}, SDL_Color{ 59, 130, 246,  44}},
        {"Amber Gold",     SDL_Color{245, 158,  11, 255}, SDL_Color{245, 158,  11,  44}},
        {"Clinical Coral", SDL_Color{244,  63,  94, 255}, SDL_Color{244,  63,  94,  44}},
    }};
    return presets;
}

const char* themeName(ThemeId id) {
    switch (id) {
        case ThemeId::Graphite:      return "Graphite";
        case ThemeId::MedicalBlue:   return "Medical Blue";
        case ThemeId::MedicalGreen:  return "Medical Green";
        case ThemeId::VioletAI:      return "Violet AI";
        case ThemeId::ClinicalLight: return "Clinical Light";
        default:                     return "Graphite";
    }
}

ThemeId themeIdFromName(const std::string& name) {
    if (name == "Medical Blue")   return ThemeId::MedicalBlue;
    if (name == "Medical Green")  return ThemeId::MedicalGreen;
    if (name == "Violet AI")      return ThemeId::VioletAI;
    if (name == "Clinical Light") return ThemeId::ClinicalLight;
    return ThemeId::Graphite;
}

ThemePalette buildTheme(ThemeId id, int accentIndex) {
    ThemePalette p{};
    p.id = id;
    p.name = themeName(id);
    p.statusOk  = SDL_Color{ 34, 197,  94, 255};
    p.statusWarn= SDL_Color{245, 158,  11, 255};
    p.statusErr = SDL_Color{239,  68,  68, 255};

    switch (id) {
        case ThemeId::Graphite:
            p.isLight      = false;
            p.bgPrimary    = SDL_Color{ 14,  15,  18, 255};
            p.bgSecondary  = SDL_Color{ 22,  24,  29, 255};
            p.bgCard       = SDL_Color{ 28,  30,  36, 255};
            p.bgUserBubble = SDL_Color{ 38,  41,  50, 255};
            p.bgAiBubble   = SDL_Color{ 24,  26,  32, 255};
            p.bgInput      = SDL_Color{ 30,  32,  39, 255};
            p.bgHover      = SDL_Color{ 46,  49,  59, 255};
            p.border       = SDL_Color{ 52,  56,  66, 255};
            p.borderStrong = SDL_Color{ 78,  84,  98, 255};
            p.textPrimary  = SDL_Color{240, 242, 246, 255};
            p.textSecondary= SDL_Color{185, 191, 204, 255};
            p.textMuted    = SDL_Color{122, 129, 145, 255};
            break;

        case ThemeId::MedicalBlue:
            p.isLight      = false;
            p.bgPrimary    = SDL_Color{  8,  17,  32, 255};
            p.bgSecondary  = SDL_Color{ 13,  26,  48, 255};
            p.bgCard       = SDL_Color{ 18,  34,  62, 255};
            p.bgUserBubble = SDL_Color{ 23,  48,  84, 255};
            p.bgAiBubble   = SDL_Color{ 15,  30,  55, 255};
            p.bgInput      = SDL_Color{ 17,  34,  60, 255};
            p.bgHover      = SDL_Color{ 29,  56,  96, 255};
            p.border       = SDL_Color{ 34,  64, 108, 255};
            p.borderStrong = SDL_Color{ 54,  96, 156, 255};
            p.textPrimary  = SDL_Color{235, 244, 255, 255};
            p.textSecondary= SDL_Color{174, 198, 228, 255};
            p.textMuted    = SDL_Color{114, 142, 178, 255};
            break;

        case ThemeId::MedicalGreen:
            p.isLight      = false;
            p.bgPrimary    = SDL_Color{  8,  16,  14, 255};
            p.bgSecondary  = SDL_Color{ 13,  24,  21, 255};
            p.bgCard       = SDL_Color{ 18,  33,  29, 255};
            p.bgUserBubble = SDL_Color{ 22,  48,  40, 255};
            p.bgAiBubble   = SDL_Color{ 15,  29,  25, 255};
            p.bgInput      = SDL_Color{ 17,  32,  28, 255};
            p.bgHover      = SDL_Color{ 28,  56,  48, 255};
            p.border       = SDL_Color{ 35,  68,  58, 255};
            p.borderStrong = SDL_Color{ 52,  98,  84, 255};
            p.textPrimary  = SDL_Color{234, 248, 243, 255};
            p.textSecondary= SDL_Color{172, 209, 196, 255};
            p.textMuted    = SDL_Color{110, 152, 138, 255};
            break;

        case ThemeId::VioletAI:
            p.isLight      = false;
            p.bgPrimary    = SDL_Color{ 16,  14,  24, 255};
            p.bgSecondary  = SDL_Color{ 24,  21,  37, 255};
            p.bgCard       = SDL_Color{ 31,  27,  48, 255};
            p.bgUserBubble = SDL_Color{ 47,  39,  74, 255};
            p.bgAiBubble   = SDL_Color{ 27,  24,  43, 255};
            p.bgInput      = SDL_Color{ 32,  28,  50, 255};
            p.bgHover      = SDL_Color{ 54,  46,  84, 255};
            p.border       = SDL_Color{ 64,  55,  98, 255};
            p.borderStrong = SDL_Color{ 94,  82, 140, 255};
            p.textPrimary  = SDL_Color{242, 239, 255, 255};
            p.textSecondary= SDL_Color{194, 186, 224, 255};
            p.textMuted    = SDL_Color{132, 124, 168, 255};
            break;

        case ThemeId::ClinicalLight:
        default:
            p.isLight      = true;
            p.bgPrimary    = SDL_Color{243, 246, 250, 255};
            p.bgSecondary  = SDL_Color{255, 255, 255, 255};
            p.bgCard       = SDL_Color{234, 239, 245, 255};
            p.bgUserBubble = SDL_Color{221, 233, 246, 255};
            p.bgAiBubble   = SDL_Color{255, 255, 255, 255};
            p.bgInput      = SDL_Color{255, 255, 255, 255};
            p.bgHover      = SDL_Color{224, 231, 240, 255};
            p.border       = SDL_Color{206, 214, 226, 255};
            p.borderStrong = SDL_Color{164, 176, 194, 255};
            p.textPrimary  = SDL_Color{ 18,  24,  38, 255};
            p.textSecondary= SDL_Color{ 64,  76,  98, 255};
            p.textMuted    = SDL_Color{112, 124, 144, 255};
            break;
    }

    const auto& presets = getAccentPresets();
    int safeIdx = accentIndex;
    if (safeIdx < 0 || safeIdx >= static_cast<int>(presets.size())) safeIdx = 0;

    p.accent = presets[safeIdx].primary;
    p.accentSoft = p.isLight
        ? SDL_Color{p.accent.r, p.accent.g, p.accent.b, 38}
        : presets[safeIdx].soft;

    float luma = 0.299f * p.accent.r + 0.587f * p.accent.g + 0.114f * p.accent.b;
    p.textOnAccent = (luma > 158.0f) ? SDL_Color{14, 18, 24, 255} : SDL_Color{250, 252, 255, 255};
    p.selectionBg  = SDL_Color{p.accent.r, p.accent.g, p.accent.b, 92};
    return p;
}

} // namespace medai
