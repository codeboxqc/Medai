#include "ui/SystemFont.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

#if defined(_WIN32)
    #include <windows.h>
    #include <shlobj.h>
#elif defined(MEDAI_HAS_FONTCONFIG)
    #include <fontconfig/fontconfig.h>
#endif

namespace fs = std::filesystem;

namespace medai {

size_t utf8Prev(const std::string& s, size_t idx) {
    if (idx == 0) return 0;
    size_t i = std::min(idx, s.size()) - 1;
    while (i > 0 && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) {
        --i;
    }
    return i;
}

size_t utf8Next(const std::string& s, size_t idx) {
    if (idx >= s.size()) return s.size();
    size_t i = idx + 1;
    while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) {
        ++i;
    }
    return i;
}

std::string sanitizeDisplayText(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (size_t i = 0; i < input.size(); ++i) {
        char c = input[i];
        if (c == '\r') {
            if (i + 1 < input.size() && input[i + 1] == '\n') continue;
            out.push_back('\n');
        } else if (c == '\t') {
            out.append("    ");
        } else {
            out.push_back(c);
        }
    }
    return out;
}

namespace {

std::string firstExisting(const std::vector<std::string>& candidates) {
    std::error_code ec;
    for (const auto& c : candidates) {
        if (!c.empty() && fs::exists(c, ec) && fs::is_regular_file(c, ec)) {
            return c;
        }
    }
    return {};
}

#if defined(MEDAI_HAS_FONTCONFIG)
std::string queryFontconfig(const char* patternStr) {
    FcPattern* pat = FcNameParse(reinterpret_cast<const FcChar8*>(patternStr));
    if (!pat) return {};
    FcConfigSubstitute(nullptr, pat, FcMatchPattern);
    FcDefaultSubstitute(pat);
    FcResult result;
    std::string outPath;
    FcPattern* match = FcFontMatch(nullptr, pat, &result);
    if (match) {
        FcChar8* file = nullptr;
        if (FcPatternGetString(match, FC_FILE, 0, &file) == FcResultMatch && file) {
            outPath = reinterpret_cast<const char*>(file);
        }
        FcPatternDestroy(match);
    }
    FcPatternDestroy(pat);
    return outPath;
}
#endif

} // namespace

SystemFontManager::~SystemFontManager() {
    shutdown();
}

void SystemFontManager::resolveSystemFontPaths() {
#if defined(_WIN32)
    wchar_t winFonts[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_FONTS, nullptr, 0, winFonts))) {
        fs::path fdir(winFonts);
        uiFontPath_ = firstExisting({
            (fdir / "segoeui.ttf").string(),
            (fdir / "arial.ttf").string(),
            (fdir / "tahoma.ttf").string()
        });
        boldFontPath_ = firstExisting({
            (fdir / "segoeuib.ttf").string(),
            (fdir / "arialbd.ttf").string(),
            uiFontPath_
        });
        monoFontPath_ = firstExisting({
            (fdir / "consola.ttf").string(),
            (fdir / "lucon.ttf").string(),
            uiFontPath_
        });
    }
#elif defined(__APPLE__)
    uiFontPath_ = firstExisting({
        "/System/Library/Fonts/SFNS.ttf",
        "/System/Library/Fonts/SFNSText.ttf",
        "/System/Library/Fonts/HelveticaNeue.ttc",
        "/System/Library/Fonts/Helvetica.ttc",
        "/System/Library/Fonts/Supplemental/Arial.ttf",
        "/Library/Fonts/Arial.ttf"
    });
    boldFontPath_ = firstExisting({
        "/System/Library/Fonts/Supplemental/Arial Bold.ttf",
        uiFontPath_
    });
    monoFontPath_ = firstExisting({
        "/System/Library/Fonts/Menlo.ttc",
        "/System/Library/Fonts/SFNSMono.ttf",
        "/System/Library/Fonts/Monaco.ttf",
        uiFontPath_
    });
#else
    #if defined(MEDAI_HAS_FONTCONFIG)
        if (!fcInitialized_) {
            fcInitialized_ = (FcInit() == FcTrue);
        }
        if (fcInitialized_) {
            uiFontPath_   = queryFontconfig("sans-serif:weight=regular");
            boldFontPath_ = queryFontconfig("sans-serif:weight=bold");
            monoFontPath_ = queryFontconfig("monospace:weight=regular");
        }
    #endif
    if (uiFontPath_.empty()) {
        uiFontPath_ = firstExisting({
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
            "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
            "/usr/share/fonts/truetype/ubuntu/Ubuntu-R.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
            "/usr/share/fonts/TTF/DejaVuSans.ttf",
            "/usr/share/fonts/cantarell/Cantarell-Regular.otf"
        });
    }
    if (boldFontPath_.empty()) {
        boldFontPath_ = firstExisting({
            "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
            "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf",
            "/usr/share/fonts/truetype/ubuntu/Ubuntu-B.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
            "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
            uiFontPath_
        });
    }
    if (monoFontPath_.empty()) {
        monoFontPath_ = firstExisting({
            "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
            "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
            uiFontPath_
        });
    }
#endif
}

bool SystemFontManager::init(SDL_Renderer* renderer, float displayScale) {
    renderer_ = renderer;
    scale_ = std::clamp(displayScale, 1.0f, 3.0f);
    keyScratch_.reserve(256);
    cache_.reserve(kMaxCacheEntries);
    if (!TTF_Init()) {
        SDL_Log("TTF_Init failed: %s (falling back to SDL_RenderDebugText)", SDL_GetError());
        ttfReady_ = false;
        return true;
    }
    resolveSystemFontPaths();
    openFonts();
    return true;
}

void SystemFontManager::setDisplayScale(float displayScale) {
    float clamped = std::clamp(displayScale, 1.0f, 3.0f);
    if (std::abs(clamped - scale_) < 0.05f) return;
    scale_ = clamped;
    clearCache();
    closeFonts();
    openFonts();
}

void SystemFontManager::openFonts() {
    if (uiFontPath_.empty()) {
        ttfReady_ = false;
        return;
    }
    auto openRole = [&](int idx, const std::string& path, float pt, bool syntheticBold) {
        const std::string& p = path.empty() ? uiFontPath_ : path;
        fonts_[idx] = TTF_OpenFont(p.c_str(), pt * scale_);
        if (fonts_[idx] && syntheticBold && p == uiFontPath_) {
            TTF_SetFontStyle(fonts_[idx], TTF_STYLE_BOLD);
        }
    };

    openRole(0, uiFontPath_,   12.0f, false);
    openRole(1, uiFontPath_,   15.0f, false);
    openRole(2, boldFontPath_, 15.0f, true);
    openRole(3, boldFontPath_, 18.0f, true);
    openRole(4, boldFontPath_, 24.0f, true);
    openRole(5, monoFontPath_, 13.0f, false);

    ttfReady_ = (fonts_[1] != nullptr);
}

void SystemFontManager::closeFonts() {
    for (int i = 0; i < 6; ++i) {
        if (fonts_[i]) {
            TTF_CloseFont(fonts_[i]);
            fonts_[i] = nullptr;
        }
    }
}

void SystemFontManager::clearCache() {
    for (auto& [k, entry] : cache_) {
        if (entry.tex) SDL_DestroyTexture(entry.tex);
    }
    cache_.clear();
    lru_.clear();
}

void SystemFontManager::shutdown() {
    clearCache();
    closeFonts();
    if (TTF_WasInit()) {
        TTF_Quit();
    }
#if defined(MEDAI_HAS_FONTCONFIG)
    if (fcInitialized_) {
        FcFini();
        fcInitialized_ = false;
    }
#endif
}

TTF_Font* SystemFontManager::getFont(FontRole role) {
    int idx = static_cast<int>(role);
    if (idx < 0 || idx >= 6) idx = 1;
    return fonts_[idx] ? fonts_[idx] : fonts_[1];
}

float SystemFontManager::lineHeight(FontRole role) {
    if (TTF_Font* f = getFont(role)) {
        return static_cast<float>(TTF_GetFontLineSkip(f));
    }
    return 14.0f * scale_;
}

void SystemFontManager::measureSlice(FontRole role, const char* data, size_t len, float& outW, float& outH) {
    if (!data || len == 0) {
        outW = 0.0f;
        outH = lineHeight(role);
        return;
    }
    if (TTF_Font* f = getFont(role)) {
        int w = 0, h = 0;
        if (TTF_GetStringSize(f, data, len, &w, &h)) {
            outW = static_cast<float>(w);
            outH = static_cast<float>(h);
            return;
        }
    }
    outW = static_cast<float>(len) * SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE * scale_;
    outH = lineHeight(role);
}

void SystemFontManager::measureText(FontRole role, const std::string& text, float& outW, float& outH) {
    measureSlice(role, text.data(), text.size(), outW, outH);
}

void SystemFontManager::drawText(FontRole role, const std::string& text, float x, float y, SDL_Color color) {
    if (text.empty() || !renderer_ || color.a == 0) return;

    TTF_Font* f = getFont(role);
    if (!f) {
        SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
        SDL_SetRenderScale(renderer_, scale_, scale_);
        SDL_RenderDebugText(renderer_, x / scale_, y / scale_, text.c_str());
        SDL_SetRenderScale(renderer_, 1.0f, 1.0f);
        return;
    }

    // Build cache key into reusable scratch buffer (zero heap allocation on cache hit)
    char prefix[16];
    int plen = std::snprintf(prefix, sizeof(prefix), "%d:%02X%02X%02X%02X:",
                             static_cast<int>(role), color.r, color.g, color.b, color.a);
    keyScratch_.assign(prefix, static_cast<size_t>(plen));
    keyScratch_.append(text);

    auto it = cache_.find(keyScratch_);
    if (it != cache_.end()) {
        lru_.splice(lru_.begin(), lru_, it->second.lruIt);
        SDL_FRect dst{std::round(x), std::round(y), it->second.w, it->second.h};
        SDL_RenderTexture(renderer_, it->second.tex, nullptr, &dst);
        return;
    }

    SDL_Surface* surf = TTF_RenderText_Blended(f, text.c_str(), text.size(), color);
    if (!surf) return;

    SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer_, surf);
    float w = static_cast<float>(surf->w);
    float h = static_cast<float>(surf->h);
    SDL_DestroySurface(surf);
    if (!tex) return;

    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);

    if (cache_.size() >= kMaxCacheEntries && !lru_.empty()) {
        const std::string& evictKey = lru_.back();
        auto evIt = cache_.find(evictKey);
        if (evIt != cache_.end()) {
            if (evIt->second.tex) SDL_DestroyTexture(evIt->second.tex);
            cache_.erase(evIt);
        }
        lru_.pop_back();
    }

    lru_.push_front(keyScratch_);
    cache_.emplace(keyScratch_, CacheEntry{tex, w, h, lru_.begin()});
    SDL_FRect dst{std::round(x), std::round(y), w, h};
    SDL_RenderTexture(renderer_, tex, nullptr, &dst);
}

std::vector<WrappedLine> SystemFontManager::wrapText(FontRole role, const std::string& text, float maxWidth) {
    std::vector<WrappedLine> lines;
    if (maxWidth <= 20.0f) maxWidth = 20.0f;
    if (text.empty()) {
        lines.push_back({"", 0, 0});
        return lines;
    }

    size_t pos = 0;
    const size_t n = text.size();
    const char* raw = text.data();

    while (pos <= n) {
        size_t hardEnd = text.find('\n', pos);
        bool hasNewline = (hardEnd != std::string::npos);
        size_t paraEnd = hasNewline ? hardEnd : n;

        if (pos == paraEnd) {
            lines.push_back({"", pos, pos});
        } else {
            size_t lineStart = pos;
            while (lineStart < paraEnd) {
                float fullW = 0.0f, fullH = 0.0f;
                size_t remLen = paraEnd - lineStart;
                measureSlice(role, raw + lineStart, remLen, fullW, fullH);
                if (fullW <= maxWidth) {
                    lines.push_back({text.substr(lineStart, remLen), lineStart, paraEnd});
                    lineStart = paraEnd;
                    break;
                }

                // Zero-allocation binary search using measureSlice (no substr heap copies!)
                size_t lo = utf8Next(text, lineStart);
                size_t hi = paraEnd;
                size_t best = lo;
                while (lo <= hi) {
                    size_t mid = lo + (hi - lo) / 2;
                    while (mid < paraEnd && (static_cast<unsigned char>(text[mid]) & 0xC0) == 0x80) ++mid;
                    if (mid > hi) mid = utf8Prev(text, hi);
                    if (mid <= lineStart) mid = utf8Next(text, lineStart);

                    float w = 0.0f, h = 0.0f;
                    measureSlice(role, raw + lineStart, mid - lineStart, w, h);
                    if (w <= maxWidth) {
                        best = mid;
                        if (mid == paraEnd) break;
                        lo = utf8Next(text, mid);
                    } else {
                        if (mid <= utf8Next(text, lineStart)) break;
                        hi = utf8Prev(text, mid);
                    }
                }

                size_t split = best;
                if (split < paraEnd) {
                    size_t space = text.rfind(' ', split);
                    if (space != std::string::npos && space > lineStart) {
                        split = space + 1;
                    }
                }
                if (split <= lineStart) split = utf8Next(text, lineStart);

                lines.push_back({text.substr(lineStart, split - lineStart), lineStart, split});
                lineStart = split;
            }
        }

        if (!hasNewline) break;
        pos = paraEnd + 1;
        if (pos == n) {
            lines.push_back({"", pos, pos});
            break;
        }
    }
    return lines;
}

size_t SystemFontManager::hitTestCharOffset(FontRole role, const std::string& lineText, float localX) {
    if (localX <= 0.0f || lineText.empty()) return 0;
    float totalW = 0.0f, totalH = 0.0f;
    measureSlice(role, lineText.data(), lineText.size(), totalW, totalH);
    if (localX >= totalW) return lineText.size();

    size_t prev = 0;
    float prevW = 0.0f;
    while (prev < lineText.size()) {
        size_t next = utf8Next(lineText, prev);
        float nextW = 0.0f, h = 0.0f;
        measureSlice(role, lineText.data(), next, nextW, h);
        float mid = (prevW + nextW) * 0.5f;
        if (localX < mid) return prev;
        prev = next;
        prevW = nextW;
    }
    return lineText.size();
}

} // namespace medai
