#pragma once

#include "core/Theme.hpp"
#include <SDL3/SDL.h>

namespace medai::draw {

inline bool pointInRect(float x, float y, const SDL_FRect& r) {
    return x >= r.x && x <= (r.x + r.w) && y >= r.y && y <= (r.y + r.h);
}

void fillRect(SDL_Renderer* r, const SDL_FRect& rect, SDL_Color c);
void fillRoundedRect(SDL_Renderer* r, const SDL_FRect& rect, float radius, SDL_Color c);
void strokeRoundedRect(SDL_Renderer* r, const SDL_FRect& rect, float radius, float thickness, SDL_Color c);
void fillVerticalGradient(SDL_Renderer* r, const SDL_FRect& rect, SDL_Color top, SDL_Color bottom);
void fillCircle(SDL_Renderer* r, float cx, float cy, float radius, SDL_Color c, int segments = 32);
void strokeCircle(SDL_Renderer* r, float cx, float cy, float radius, float thickness, SDL_Color c, int segments = 36);
void strokeArc(SDL_Renderer* r, float cx, float cy, float radius, float thickness,
               float startRad, float endRad, SDL_Color c, int segments = 28);
void fillQuad(SDL_Renderer* r, SDL_FPoint p0, SDL_FPoint p1, SDL_FPoint p2, SDL_FPoint p3,
              SDL_Color c0, SDL_Color c1, SDL_Color c2, SDL_Color c3);
void fillTriangle(SDL_Renderer* r, SDL_FPoint p0, SDL_FPoint p1, SDL_FPoint p2,
                  SDL_Color c0, SDL_Color c1, SDL_Color c2);

} // namespace medai::draw
