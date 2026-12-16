#pragma once

#include "core/AiDomain.hpp"
#include "core/Theme.hpp"
#include "ui/SystemFont.hpp"
#include <SDL3/SDL.h>
#include <array>

namespace medai {

enum class DoctorState {
    Idle = 0,
    Loading,
    Thinking,
    Responding,
    Error,
    Ready
};

class DoctorAvatar {
public:
    void update(float dtSeconds, DoctorState state, float loadProgress, bool hasTokenPulse);
    void render(SDL_Renderer* renderer, const SDL_FRect& bounds,
                const ThemePalette& theme, SystemFontManager& fonts, float scale,
                DomainIcon domain = DomainIcon::Medical,
                const std::string& specialistTitle = "");

private:
    struct Particle {
        float angle = 0.0f;
        float radius = 0.0f;
        float speed = 0.0f;
        float size = 2.0f;
    };

    float time_ = 0.0f;
    float blinkTimer_ = 2.8f;
    float blinkAmount_ = 0.0f;
    float mouthOpen_ = 0.0f;
    float voiceEnergy_ = 0.0f;
    float loadProgress_ = 0.0f;
    DoctorState state_ = DoctorState::Idle;

    std::array<Particle, 12> particles_{{
        {0.0f, 1.0f, 0.9f, 2.5f},  {0.6f, 1.12f, 1.1f, 3.0f}, {1.2f, 0.96f, 0.8f, 2.2f},
        {1.8f, 1.16f, 1.3f, 2.8f}, {2.4f, 1.04f, 0.7f, 2.4f}, {3.0f, 1.18f, 1.0f, 3.1f},
        {3.6f, 0.94f, 1.2f, 2.0f}, {4.2f, 1.10f, 0.9f, 2.6f}, {4.8f, 1.02f, 1.4f, 2.2f},
        {5.4f, 1.15f, 0.85f, 2.7f},{5.9f, 0.98f, 1.05f, 2.3f},{0.3f, 1.22f, 0.75f, 2.0f}
    }};
};

} // namespace medai
