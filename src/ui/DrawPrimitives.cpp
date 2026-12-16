#include "ui/DrawPrimitives.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace medai::draw {

namespace {

constexpr float kPi = 3.14159265358979323846f;

// Reusable scratch buffers to avoid heap allocations on every primitive draw call (60+ FPS)
thread_local std::vector<SDL_FPoint> gPtsOuter;
thread_local std::vector<SDL_FPoint> gPtsInner;
thread_local std::vector<SDL_Vertex> gVerts;
thread_local std::vector<int>        gIndices;

void buildRoundedPerimeterInto(std::vector<SDL_FPoint>& pts, const SDL_FRect& rect, float radius, int cornerSegs = 7) {
    pts.clear();
    float r = std::clamp(radius, 0.0f, std::min(rect.w, rect.h) * 0.5f);
    if (r <= 0.5f) {
        pts.push_back({rect.x, rect.y});
        pts.push_back({rect.x + rect.w, rect.y});
        pts.push_back({rect.x + rect.w, rect.y + rect.h});
        pts.push_back({rect.x, rect.y + rect.h});
        return;
    }

    const size_t needed = static_cast<size_t>(cornerSegs + 1) * 4;
    if (pts.capacity() < needed) pts.reserve(needed);

    const float cx[4] = {rect.x + rect.w - r, rect.x + rect.w - r, rect.x + r, rect.x + r};
    const float cy[4] = {rect.y + r, rect.y + rect.h - r, rect.y + rect.h - r, rect.y + r};
    const float a0[4] = {-kPi * 0.5f, 0.0f, kPi * 0.5f, kPi};
    const float invSegs = 1.0f / static_cast<float>(cornerSegs);

    for (int corner = 0; corner < 4; ++corner) {
        for (int i = 0; i <= cornerSegs; ++i) {
            float ang = a0[corner] + (kPi * 0.5f) * (static_cast<float>(i) * invSegs);
            pts.push_back({cx[corner] + std::cos(ang) * r, cy[corner] + std::sin(ang) * r});
        }
    }
}

} // namespace

void fillRect(SDL_Renderer* r, const SDL_FRect& rect, SDL_Color c) {
    if (rect.w <= 0.0f || rect.h <= 0.0f || c.a == 0) return;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderFillRect(r, &rect);
}

void fillRoundedRect(SDL_Renderer* r, const SDL_FRect& rect, float radius, SDL_Color c) {
    if (rect.w <= 0.0f || rect.h <= 0.0f || c.a == 0) return;
    buildRoundedPerimeterInto(gPtsOuter, rect, radius, 7);
    if (gPtsOuter.size() < 3) return;

    SDL_FColor fc = toFColor(c);
    const int n = static_cast<int>(gPtsOuter.size());
    gVerts.clear();
    if (gVerts.capacity() < static_cast<size_t>(n + 1)) gVerts.reserve(static_cast<size_t>(n + 1));
    gVerts.push_back(SDL_Vertex{{rect.x + rect.w * 0.5f, rect.y + rect.h * 0.5f}, fc, {0.0f, 0.0f}});
    for (const auto& pt : gPtsOuter) {
        gVerts.push_back(SDL_Vertex{pt, fc, {0.0f, 0.0f}});
    }

    gIndices.clear();
    if (gIndices.capacity() < static_cast<size_t>(n * 3)) gIndices.reserve(static_cast<size_t>(n * 3));
    for (int i = 0; i < n; ++i) {
        gIndices.push_back(0);
        gIndices.push_back(1 + i);
        gIndices.push_back(1 + ((i + 1) % n));
    }
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(r, nullptr, gVerts.data(), static_cast<int>(gVerts.size()),
                       gIndices.data(), static_cast<int>(gIndices.size()));
}

void strokeRoundedRect(SDL_Renderer* r, const SDL_FRect& rect, float radius, float thickness, SDL_Color c) {
    if (rect.w <= 0.0f || rect.h <= 0.0f || thickness <= 0.0f || c.a == 0) return;
    buildRoundedPerimeterInto(gPtsOuter, rect, radius, 7);
    SDL_FRect innerRect{
        rect.x + thickness,
        rect.y + thickness,
        std::max(0.0f, rect.w - thickness * 2.0f),
        std::max(0.0f, rect.h - thickness * 2.0f)
    };
    buildRoundedPerimeterInto(gPtsInner, innerRect, std::max(0.0f, radius - thickness), 7);
    if (gPtsOuter.size() != gPtsInner.size() || gPtsOuter.empty()) return;

    SDL_FColor fc = toFColor(c);
    const int n = static_cast<int>(gPtsOuter.size());
    gVerts.clear();
    if (gVerts.capacity() < static_cast<size_t>(n * 2)) gVerts.reserve(static_cast<size_t>(n * 2));
    for (int i = 0; i < n; ++i) {
        gVerts.push_back(SDL_Vertex{gPtsOuter[i], fc, {0.0f, 0.0f}});
        gVerts.push_back(SDL_Vertex{gPtsInner[i], fc, {0.0f, 0.0f}});
    }

    gIndices.clear();
    if (gIndices.capacity() < static_cast<size_t>(n * 6)) gIndices.reserve(static_cast<size_t>(n * 6));
    for (int i = 0; i < n; ++i) {
        int next = (i + 1) % n;
        int o0 = i * 2, i0 = i * 2 + 1;
        int o1 = next * 2, i1 = next * 2 + 1;
        gIndices.push_back(o0); gIndices.push_back(o1); gIndices.push_back(i0);
        gIndices.push_back(i0); gIndices.push_back(o1); gIndices.push_back(i1);
    }
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(r, nullptr, gVerts.data(), static_cast<int>(gVerts.size()),
                       gIndices.data(), static_cast<int>(gIndices.size()));
}

void fillVerticalGradient(SDL_Renderer* r, const SDL_FRect& rect, SDL_Color top, SDL_Color bottom) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) return;
    SDL_FColor t = toFColor(top);
    SDL_FColor b = toFColor(bottom);
    SDL_Vertex verts[4] = {
        {{rect.x, rect.y}, t, {0, 0}},
        {{rect.x + rect.w, rect.y}, t, {0, 0}},
        {{rect.x + rect.w, rect.y + rect.h}, b, {0, 0}},
        {{rect.x, rect.y + rect.h}, b, {0, 0}}
    };
    const int idx[6] = {0, 1, 2, 0, 2, 3};
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(r, nullptr, verts, 4, idx, 6);
}

void fillCircle(SDL_Renderer* r, float cx, float cy, float radius, SDL_Color c, int segments) {
    if (radius <= 0.0f || c.a == 0 || segments < 3) return;
    SDL_FColor fc = toFColor(c);
    gVerts.clear();
    if (gVerts.capacity() < static_cast<size_t>(segments + 2)) gVerts.reserve(static_cast<size_t>(segments + 2));
    gVerts.push_back(SDL_Vertex{{cx, cy}, fc, {0, 0}});
    const float step = (2.0f * kPi) / static_cast<float>(segments);
    for (int i = 0; i <= segments; ++i) {
        float ang = step * static_cast<float>(i);
        gVerts.push_back(SDL_Vertex{{cx + std::cos(ang) * radius, cy + std::sin(ang) * radius}, fc, {0, 0}});
    }

    gIndices.clear();
    if (gIndices.capacity() < static_cast<size_t>(segments * 3)) gIndices.reserve(static_cast<size_t>(segments * 3));
    for (int i = 0; i < segments; ++i) {
        gIndices.push_back(0);
        gIndices.push_back(i + 1);
        gIndices.push_back(i + 2);
    }
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(r, nullptr, gVerts.data(), static_cast<int>(gVerts.size()),
                       gIndices.data(), static_cast<int>(gIndices.size()));
}

void strokeCircle(SDL_Renderer* r, float cx, float cy, float radius, float thickness, SDL_Color c, int segments) {
    strokeArc(r, cx, cy, radius, thickness, 0.0f, 2.0f * kPi, c, segments);
}

void strokeArc(SDL_Renderer* r, float cx, float cy, float radius, float thickness,
               float startRad, float endRad, SDL_Color c, int segments) {
    if (radius <= 0.0f || thickness <= 0.0f || c.a == 0 || segments < 2) return;
    float rIn = std::max(0.0f, radius - thickness * 0.5f);
    float rOut = radius + thickness * 0.5f;
    SDL_FColor fc = toFColor(c);

    gVerts.clear();
    if (gVerts.capacity() < static_cast<size_t>((segments + 1) * 2)) {
        gVerts.reserve(static_cast<size_t>((segments + 1) * 2));
    }
    const float invSeg = 1.0f / static_cast<float>(segments);
    for (int i = 0; i <= segments; ++i) {
        float t = static_cast<float>(i) * invSeg;
        float ang = startRad + (endRad - startRad) * t;
        float ca = std::cos(ang), sa = std::sin(ang);
        gVerts.push_back(SDL_Vertex{{cx + ca * rOut, cy + sa * rOut}, fc, {0, 0}});
        gVerts.push_back(SDL_Vertex{{cx + ca * rIn,  cy + sa * rIn},  fc, {0, 0}});
    }

    gIndices.clear();
    if (gIndices.capacity() < static_cast<size_t>(segments * 6)) {
        gIndices.reserve(static_cast<size_t>(segments * 6));
    }
    for (int i = 0; i < segments; ++i) {
        int a = i * 2, b = i * 2 + 1, d = (i + 1) * 2, e = (i + 1) * 2 + 1;
        gIndices.push_back(a); gIndices.push_back(d); gIndices.push_back(b);
        gIndices.push_back(b); gIndices.push_back(d); gIndices.push_back(e);
    }
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(r, nullptr, gVerts.data(), static_cast<int>(gVerts.size()),
                       gIndices.data(), static_cast<int>(gIndices.size()));
}

void fillQuad(SDL_Renderer* r, SDL_FPoint p0, SDL_FPoint p1, SDL_FPoint p2, SDL_FPoint p3,
              SDL_Color c0, SDL_Color c1, SDL_Color c2, SDL_Color c3) {
    SDL_Vertex verts[4] = {
        {p0, toFColor(c0), {0, 0}},
        {p1, toFColor(c1), {0, 0}},
        {p2, toFColor(c2), {0, 0}},
        {p3, toFColor(c3), {0, 0}}
    };
    const int idx[6] = {0, 1, 2, 0, 2, 3};
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(r, nullptr, verts, 4, idx, 6);
}

void fillTriangle(SDL_Renderer* r, SDL_FPoint p0, SDL_FPoint p1, SDL_FPoint p2,
                  SDL_Color c0, SDL_Color c1, SDL_Color c2) {
    SDL_Vertex verts[3] = {
        {p0, toFColor(c0), {0, 0}},
        {p1, toFColor(c1), {0, 0}},
        {p2, toFColor(c2), {0, 0}}
    };
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(r, nullptr, verts, 3, nullptr, 0);
}

} // namespace medai::draw
