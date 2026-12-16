#include "ui/DoctorAvatar.hpp"
#include "ui/DrawPrimitives.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace medai {

void DoctorAvatar::update(float dtSeconds, DoctorState state, float loadProgress, bool hasTokenPulse) {
    dtSeconds = std::clamp(dtSeconds, 0.001f, 0.05f);
    time_ += dtSeconds;
    state_ = state;
    loadProgress_ = std::clamp(loadProgress, 0.0f, 1.0f);

    // Natural blinking
    blinkTimer_ -= dtSeconds;
    if (blinkTimer_ <= 0.0f) {
        blinkTimer_ = 2.6f + 1.8f * (0.5f + 0.5f * std::sin(time_ * 1.7f));
    }
    if (blinkTimer_ < 0.16f) {
        float t = blinkTimer_ / 0.16f;
        blinkAmount_ = std::sin(t * 3.1415926f);
    } else {
        blinkAmount_ = 0.0f;
    }

    // Speech mouth articulation & voice wave energy
    if (state_ == DoctorState::Responding) {
        if (hasTokenPulse) voiceEnergy_ = 1.0f;
        else voiceEnergy_ = std::max(0.25f, voiceEnergy_ - dtSeconds * 2.4f);
        float speechOsc = 0.5f + 0.5f * std::sin(time_ * 17.0f) * std::cos(time_ * 7.3f);
        float targetOpen = 0.25f + 0.75f * speechOsc * voiceEnergy_;
        mouthOpen_ += (targetOpen - mouthOpen_) * std::min(1.0f, dtSeconds * 16.0f);
    } else {
        voiceEnergy_ = std::max(0.0f, voiceEnergy_ - dtSeconds * 4.0f);
        mouthOpen_ += (0.0f - mouthOpen_) * std::min(1.0f, dtSeconds * 12.0f);
    }

    for (auto& p : particles_) {
        float mult = (state_ == DoctorState::Thinking) ? 1.8f : 0.45f;
        p.angle += p.speed * mult * dtSeconds;
    }
}

void DoctorAvatar::render(SDL_Renderer* r, const SDL_FRect& bounds,
                          const ThemePalette& theme, SystemFontManager& fonts, float scale,
                          DomainIcon domain, const std::string& specialistTitle) {
    // Card container
    draw::fillRoundedRect(r, bounds, 16.0f * scale, theme.bgCard);
    draw::strokeRoundedRect(r, bounds, 16.0f * scale, 1.0f, theme.border);

    float cx = bounds.x + bounds.w * 0.5f;
    float bodyAreaH = std::max(140.0f * scale, bounds.h - 58.0f * scale);
    float s = std::min(bounds.w, bodyAreaH) / 235.0f;
    s = std::clamp(s, 0.55f, 1.65f);

    float breath = std::sin(time_ * 2.1f) * 2.6f * s;
    float headNod = (state_ == DoctorState::Responding) ? std::sin(time_ * 5.2f) * 2.2f * s : 0.0f;
    float shakeX = (state_ == DoctorState::Error) ? std::sin(time_ * 24.0f) * 2.0f * s : 0.0f;

    float cy = bounds.y + bodyAreaH * 0.47f + breath * 0.4f;

    // Ambient glow behind doctor based on state
    SDL_Color stateAccent = theme.accent;
    if (state_ == DoctorState::Ready)  stateAccent = theme.statusOk;
    if (state_ == DoctorState::Error)  stateAccent = theme.statusErr;
    if (state_ == DoctorState::Loading)stateAccent = theme.statusWarn;

    float glowPulse = 0.5f + 0.5f * std::sin(time_ * 3.0f);
    draw::fillCircle(r, cx, cy, 82.0f * s, withAlpha(stateAccent, static_cast<Uint8>(18 + 14 * glowPulse)), 40);
    draw::fillCircle(r, cx, cy, 60.0f * s, withAlpha(stateAccent, static_cast<Uint8>(26 + 16 * glowPulse)), 36);

    if (domain != DomainIcon::Medical) {
        float speed = (state_ == DoctorState::Thinking || state_ == DoctorState::Responding) ? 2.1f : 0.8f;
        if (domain == DomainIcon::Math) {
            // Animated Mathematics: rotating geometric polygons, coordinate axes & sine wave
            draw::fillRect(r, {cx - 64.0f * s, cy - 0.5f, 128.0f * s, 1.0f}, withAlpha(theme.borderStrong, 150));
            draw::fillRect(r, {cx - 0.5f, cy - 64.0f * s, 1.0f, 128.0f * s}, withAlpha(theme.borderStrong, 150));
            for (int ring = 0; ring < 2; ++ring) {
                float rad = (48.0f - ring * 18.0f) * s;
                float rot = time_ * speed * (ring == 0 ? 0.7f : -1.1f);
                draw::strokeArc(r, cx, cy, rad, 2.5f * s, rot, rot + 4.4f, stateAccent, 28);
            }
            for (int i = 0; i < 16; ++i) {
                float x0 = cx - 56.0f * s + i * 7.0f * s;
                float y0 = cy + std::sin(time_ * 3.5f * speed + i * 0.45f) * 18.0f * s * (0.4f + 0.6f * voiceEnergy_);
                draw::fillCircle(r, x0, y0, 2.5f * s, withAlpha(stateAccent, 210), 10);
            }
            draw::fillCircle(r, cx, cy, 10.0f * s, stateAccent, 20);
        } else if (domain == DomainIcon::Physics) {
            // Animated Physics: 3 tilted atomic orbitals + orbiting electrons + nucleus
            for (int orb = 0; orb < 3; ++orb) {
                float tilt = orb * 1.0472f + time_ * 0.25f * speed;
                for (int seg = 0; seg < 24; ++seg) {
                    float a = (6.283185f * seg) / 24.0f;
                    float ex = std::cos(a) * 58.0f * s;
                    float ey = std::sin(a) * 22.0f * s;
                    float rx = ex * std::cos(tilt) - ey * std::sin(tilt);
                    float ry = ex * std::sin(tilt) + ey * std::cos(tilt);
                    draw::fillCircle(r, cx + rx, cy + ry, 1.4f * s, withAlpha(stateAccent, 110), 8);
                }
                float eAng = time_ * 2.4f * speed + orb * 2.1f;
                float ex = std::cos(eAng) * 58.0f * s;
                float ey = std::sin(eAng) * 22.0f * s;
                float rx = ex * std::cos(tilt) - ey * std::sin(tilt);
                float ry = ex * std::sin(tilt) + ey * std::cos(tilt);
                draw::fillCircle(r, cx + rx, cy + ry, 4.5f * s, stateAccent, 14);
            }
            draw::fillCircle(r, cx, cy, 11.0f * s, stateAccent, 24);
        } else if (domain == DomainIcon::MegaScience) {
            // Animated MegaScience: rotating DNA double helix & molecular nodes
            for (int i = 0; i < 12; ++i) {
                float yOff = (i - 5.5f) * 10.0f * s;
                float phase = time_ * 2.6f * speed + i * 0.55f;
                float x1 = cx + std::sin(phase) * 34.0f * s;
                float x2 = cx - std::sin(phase) * 34.0f * s;
                draw::fillRect(r, {std::min(x1, x2), cy + yOff - 1.0f, std::abs(x2 - x1), 2.0f},
                               withAlpha(stateAccent, 90));
                draw::fillCircle(r, x1, cy + yOff, 4.0f * s, stateAccent, 12);
                draw::fillCircle(r, x2, cy + yOff, 4.0f * s, withAlpha(theme.textPrimary, 210), 12);
            }
        } else if (domain == DomainIcon::Code) {
            // Animated Code Specialist: terminal frame + pulsing syntax/matrix bars
            SDL_FRect term{cx - 56.0f * s, cy - 42.0f * s, 112.0f * s, 84.0f * s};
            draw::fillRoundedRect(r, term, 10.0f * s, theme.bgPrimary);
            draw::strokeRoundedRect(r, term, 10.0f * s, 1.8f * s, stateAccent);
            draw::fillCircle(r, term.x + 12.0f * s, term.y + 11.0f * s, 3.0f * s, theme.statusErr, 10);
            draw::fillCircle(r, term.x + 22.0f * s, term.y + 11.0f * s, 3.0f * s, theme.statusWarn, 10);
            draw::fillCircle(r, term.x + 32.0f * s, term.y + 11.0f * s, 3.0f * s, theme.statusOk, 10);
            for (int row = 0; row < 5; ++row) {
                float animW = (28.0f + 46.0f * (0.5f + 0.5f * std::sin(time_ * 2.8f * speed + row * 1.3f))) * s;
                float indent = ((row % 2 == 1) ? 14.0f : 0.0f) * s;
                SDL_Color barC = (row % 2 == 0) ? stateAccent : withAlpha(theme.textSecondary, 180);
                draw::fillRoundedRect(r, {term.x + 12.0f * s + indent, term.y + 24.0f * s + row * 11.0f * s, animW, 5.0f * s},
                                      2.5f * s, barC);
            }
        } else {
            // Animated Neural / Custom Specialist: 8-node interconnected neural constellation
            SDL_FPoint nodes[8];
            for (int n = 0; n < 8; ++n) {
                float ang = time_ * 0.7f * speed + n * 0.785398f;
                float rad = (44.0f + 10.0f * std::sin(time_ * 2.2f + n * 1.5f)) * s;
                nodes[n] = {cx + std::cos(ang) * rad, cy + std::sin(ang) * rad};
            }
            for (int n = 0; n < 8; ++n) {
                SDL_FPoint nxt = nodes[(n + 1) % 8];
                draw::fillQuad(r, nodes[n], {nodes[n].x + 1.5f, nodes[n].y + 1.5f},
                               {nxt.x + 1.5f, nxt.y + 1.5f}, nxt,
                               withAlpha(stateAccent, 95), withAlpha(stateAccent, 95),
                               withAlpha(stateAccent, 95), withAlpha(stateAccent, 95));
                draw::fillQuad(r, {cx, cy}, {cx + 1.2f, cy + 1.2f},
                               {nodes[n].x + 1.2f, nodes[n].y + 1.2f}, nodes[n],
                               withAlpha(stateAccent, 120), withAlpha(stateAccent, 60),
                               withAlpha(stateAccent, 60), withAlpha(stateAccent, 120));
            }
            for (int n = 0; n < 8; ++n) {
                draw::fillCircle(r, nodes[n].x, nodes[n].y, 4.5f * s, stateAccent, 14);
            }
            draw::fillCircle(r, cx, cy, 12.0f * s, stateAccent, 22);
        }

        float footerY = bounds.y + bounds.h - 48.0f * scale;
        draw::fillRect(r, {bounds.x + 12.0f * scale, footerY, bounds.w - 24.0f * scale, 1.0f}, theme.border);
        std::string readyText = specialistTitle.empty()
            ? std::string(domainIconName(domain)) + " AI · Ready"
            : (specialistTitle + " · Ready");
        const char* domLabel = readyText.c_str();
        if (state_ == DoctorState::Thinking) domLabel = "Reasoning...";
        else if (state_ == DoctorState::Responding) domLabel = "Streaming Answer...";
        float dotX = bounds.x + 20.0f * scale;
        float dotY = footerY + 24.0f * scale;
        draw::fillCircle(r, dotX, dotY, 4.5f * scale, stateAccent, 16);
        float tw = 0.0f, th = 0.0f;
        fonts.measureText(FontRole::Small, domLabel, tw, th);
        fonts.drawText(FontRole::Small, domLabel, dotX + 10.0f * scale, dotY - th * 0.5f, theme.textSecondary);
        return;
    }

    // Thinking orbiting neural particles
    if (state_ == DoctorState::Thinking || state_ == DoctorState::Loading) {
        for (size_t i = 0; i < particles_.size(); ++i) {
            const auto& p = particles_[i];
            float rx = 64.0f * s * p.radius;
            float ry = 46.0f * s * p.radius;
            float px = cx + std::cos(p.angle) * rx;
            float py = cy - 12.0f * s + std::sin(p.angle) * ry;
            Uint8 alpha = (state_ == DoctorState::Thinking) ? 210 : 120;
            draw::fillCircle(r, px, py, p.size * s, withAlpha(stateAccent, alpha), 12);
        }
    }

    // Shoulders & Lab Coat (3D-style shaded torso)
    float torsoY = cy + 38.0f * s + breath * 0.6f;
    SDL_Color coatBase = theme.isLight ? SDL_Color{228, 236, 245, 255} : SDL_Color{224, 232, 242, 255};
    SDL_Color coatShade = theme.isLight ? SDL_Color{194, 206, 222, 255} : SDL_Color{174, 186, 204, 255};
    SDL_Color scrubCol = lerpColor(theme.bgSecondary, theme.accent, 0.55f);

    SDL_FRect coatRect{cx - 64.0f * s, torsoY, 128.0f * s, 68.0f * s};
    draw::fillRoundedRect(r, coatRect, 28.0f * s, coatBase);
    // Subtle shoulder shading
    draw::fillQuad(
        r,
        {cx - 62.0f * s, torsoY + 18.0f * s},
        {cx - 20.0f * s, torsoY + 4.0f * s},
        {cx - 26.0f * s, torsoY + 66.0f * s},
        {cx - 64.0f * s, torsoY + 66.0f * s},
        withAlpha(coatShade, 140), withAlpha(coatBase, 20), withAlpha(coatShade, 40), withAlpha(coatShade, 170)
    );
    // Inner scrub V-neck
    draw::fillTriangle(
        r,
        {cx - 22.0f * s, torsoY},
        {cx + 22.0f * s, torsoY},
        {cx, torsoY + 48.0f * s},
        scrubCol, scrubCol, lerpColor(scrubCol, SDL_Color{0, 0, 0, 255}, 0.25f)
    );
    // Coat lapels
    draw::fillTriangle(
        r,
        {cx - 26.0f * s, torsoY},
        {cx - 10.0f * s, torsoY + 38.0f * s},
        {cx - 32.0f * s, torsoY + 44.0f * s},
        coatBase, coatShade, coatShade
    );
    draw::fillTriangle(
        r,
        {cx + 26.0f * s, torsoY},
        {cx + 10.0f * s, torsoY + 38.0f * s},
        {cx + 32.0f * s, torsoY + 44.0f * s},
        coatBase, coatShade, coatShade
    );

    // Stethoscope around neck
    SDL_Color tubeCol = SDL_Color{50, 62, 78, 255};
    draw::strokeArc(r, cx, torsoY + 12.0f * s, 26.0f * s, 3.6f * s, 0.15f, 3.0f, tubeCol, 24);
    draw::fillCircle(r, cx + 22.0f * s, torsoY + 38.0f * s, 6.5f * s, SDL_Color{180, 194, 212, 255}, 20);
    draw::fillCircle(r, cx + 22.0f * s, torsoY + 38.0f * s, 3.6f * s, stateAccent, 16);

    // Medical Cross emblem on coat pocket
    float embX = cx - 38.0f * s;
    float embY = torsoY + 40.0f * s;
    draw::fillRoundedRect(r, {embX - 7.0f * s, embY - 2.3f * s, 14.0f * s, 4.6f * s}, 1.5f * s, stateAccent);
    draw::fillRoundedRect(r, {embX - 2.3f * s, embY - 7.0f * s, 4.6f * s, 14.0f * s}, 1.5f * s, stateAccent);

    // Neck with depth shadow
    float hx = cx + shakeX;
    float hy = cy - 10.0f * s + headNod;
    SDL_Color skinLight{241, 204, 180, 255};
    SDL_Color skinShade{208, 162, 138, 255};
    draw::fillRoundedRect(r, {hx - 13.0f * s, hy + 28.0f * s, 26.0f * s, 24.0f * s}, 8.0f * s, skinShade);

    // Ears
    draw::fillCircle(r, hx - 35.0f * s, hy + 2.0f * s, 7.5f * s, skinShade, 18);
    draw::fillCircle(r, hx + 35.0f * s, hy + 2.0f * s, 7.5f * s, skinShade, 18);

    // 3D-style shaded Head
    draw::fillCircle(r, hx, hy, 37.0f * s, skinShade, 40);
    draw::fillCircle(r, hx - 2.5f * s, hy - 3.0f * s, 34.5f * s, skinLight, 40);
    // Specular forehead highlight
    draw::fillCircle(r, hx - 9.0f * s, hy - 16.0f * s, 13.0f * s, withAlpha(SDL_Color{255, 244, 236, 255}, 65), 24);

    // Hair cap
    SDL_Color hairCol{38, 44, 58, 255};
    draw::fillCircle(r, hx, hy - 15.0f * s, 34.0f * s, hairCol, 32);
    // Re-carve lower face over hair cap
    draw::fillCircle(r, hx, hy + 2.0f * s, 33.5f * s, skinLight, 36);
    draw::fillRoundedRect(r, {hx - 30.0f * s, hy - 39.0f * s, 60.0f * s, 20.0f * s}, 10.0f * s, hairCol);
    // Subtle holographic AI headband sensor
    draw::strokeArc(r, hx, hy - 10.0f * s, 36.0f * s, 2.2f * s, -2.55f, -0.58f, withAlpha(stateAccent, 185), 20);

    // Eyebrows (expressive per state)
    SDL_Color browCol{44, 48, 60, 255};
    float browTilt = (state_ == DoctorState::Error) ? 3.2f * s :
                     (state_ == DoctorState::Thinking) ? -2.0f * s : 0.0f;
    draw::fillQuad(
        r,
        {hx - 20.0f * s, hy - 12.0f * s - browTilt * 0.5f},
        {hx - 7.0f * s,  hy - 13.0f * s + browTilt},
        {hx - 7.0f * s,  hy - 10.0f * s + browTilt},
        {hx - 20.0f * s, hy - 9.0f * s - browTilt * 0.5f},
        browCol, browCol, browCol, browCol
    );
    draw::fillQuad(
        r,
        {hx + 7.0f * s,  hy - 13.0f * s + browTilt},
        {hx + 20.0f * s, hy - 12.0f * s - browTilt * 0.5f},
        {hx + 20.0f * s, hy - 9.0f * s - browTilt * 0.5f},
        {hx + 7.0f * s,  hy - 10.0f * s + browTilt},
        browCol, browCol, browCol, browCol
    );

    // Eyes with blinking
    float eyeOpenH = std::max(1.2f * s, 6.2f * s * (1.0f - blinkAmount_));
    for (int side : {-1, 1}) {
        float ex = hx + side * 13.5f * s;
        float ey = hy - 3.5f * s;
        draw::fillRoundedRect(r, {ex - 6.0f * s, ey - eyeOpenH * 0.5f, 12.0f * s, eyeOpenH},
                              eyeOpenH * 0.5f, SDL_Color{248, 250, 255, 255});
        if (blinkAmount_ < 0.72f) {
            float pupilR = 3.2f * s;
            float lookX = (state_ == DoctorState::Thinking) ? std::sin(time_ * 2.5f) * 1.6f * s : 0.0f;
            draw::fillCircle(r, ex + lookX, ey, pupilR, SDL_Color{32, 46, 68, 255}, 16);
            draw::fillCircle(r, ex + lookX + 1.0f * s, ey - 1.0f * s, 1.1f * s,
                             SDL_Color{255, 255, 255, 230}, 10);
        }
    }

    // Nose bridge subtle shading
    draw::fillTriangle(
        r,
        {hx, hy - 2.0f * s},
        {hx - 3.2f * s, hy + 8.0f * s},
        {hx + 3.2f * s, hy + 8.0f * s},
        withAlpha(skinShade, 110), withAlpha(skinShade, 150), withAlpha(skinShade, 90)
    );

    // Mouth (articulated during response, friendly smile when ready, flat on error)
    float my = hy + 18.0f * s;
    if (state_ == DoctorState::Responding && mouthOpen_ > 0.08f) {
        float mw = 13.0f * s;
        float mh = (3.0f + 9.0f * mouthOpen_) * s;
        draw::fillRoundedRect(r, {hx - mw * 0.5f, my - mh * 0.4f, mw, mh}, mh * 0.45f,
                              SDL_Color{120, 48, 56, 255});
        draw::fillRoundedRect(r, {hx - mw * 0.34f, my - mh * 0.32f, mw * 0.68f, 2.2f * s}, 1.0f,
                              SDL_Color{245, 245, 248, 230});
    } else if (state_ == DoctorState::Error) {
        draw::fillRoundedRect(r, {hx - 8.0f * s, my, 16.0f * s, 2.8f * s}, 1.4f * s,
                              SDL_Color{150, 74, 72, 255});
    } else {
        // Friendly subtle smile arc
        draw::strokeArc(r, hx, my - 5.0f * s, 10.5f * s, 2.5f * s, 0.45f, 2.69f,
                        SDL_Color{158, 86, 80, 255}, 16);
    }

    // Loading holographic scan beam + progress ring
    if (state_ == DoctorState::Loading) {
        float scanPhase = 0.5f + 0.5f * std::sin(time_ * 4.2f);
        float scanY = (hy - 36.0f * s) + scanPhase * 92.0f * s;
        draw::fillRect(r, {cx - 56.0f * s, scanY - 1.5f * s, 112.0f * s, 3.0f * s},
                       withAlpha(stateAccent, 210));
        draw::fillRect(r, {cx - 52.0f * s, scanY - 8.0f * s, 104.0f * s, 16.0f * s},
                       withAlpha(stateAccent, 36));

        float ringR = 54.0f * s;
        draw::strokeCircle(r, cx, cy - 4.0f * s, ringR, 3.0f * s, withAlpha(theme.border, 140), 40);
        float startA = -1.570796f;
        float endA = startA + 6.283185f * std::max(0.03f, loadProgress_);
        draw::strokeArc(r, cx, cy - 4.0f * s, ringR, 3.6f * s, startA, endA, stateAccent, 40);
    }

    // Responding live voice spectrum bars
    if (state_ == DoctorState::Responding) {
        for (int b = 0; b < 5; ++b) {
            float bh = (4.0f + 12.0f * (0.5f + 0.5f * std::sin(time_ * 14.0f + b * 1.1f)) * voiceEnergy_) * s;
            float bx = cx - 18.0f * s + b * 8.5f * s;
            float by = bounds.y + bodyAreaH - 18.0f * s - bh * 0.5f;
            draw::fillRoundedRect(r, {bx, by, 4.0f * s, bh}, 2.0f * s, stateAccent);
        }
    }

    // Bottom Status Strip inside Avatar card
    float footerY = bounds.y + bounds.h - 48.0f * scale;
    draw::fillRect(r, {bounds.x + 12.0f * scale, footerY, bounds.w - 24.0f * scale, 1.0f}, theme.border);

    const char* label = "AI Doctor · Idle";
    char loadBuf[48];
    if (state_ == DoctorState::Loading) {
        std::snprintf(loadBuf, sizeof(loadBuf), "Scanning Model · %d%%", static_cast<int>(loadProgress_ * 100.0f));
        label = loadBuf;
    } else if (state_ == DoctorState::Thinking)   label = "Analyzing Medical Context...";
    else if (state_ == DoctorState::Responding) label = "Explaining Educational Concepts";
    else if (state_ == DoctorState::Error)      label = "Attention · Check Model Status";
    else if (state_ == DoctorState::Ready)      label = "Ready · Local AI Loaded";

    float dotX = bounds.x + 20.0f * scale;
    float dotY = footerY + 24.0f * scale;
    draw::fillCircle(r, dotX, dotY, 4.5f * scale, stateAccent, 16);

    float tw = 0.0f, th = 0.0f;
    fonts.measureText(FontRole::Small, label, tw, th);
    fonts.drawText(FontRole::Small, label, dotX + 10.0f * scale, dotY - th * 0.5f, theme.textSecondary);
}

} // namespace medai
