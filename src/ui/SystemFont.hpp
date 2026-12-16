#pragma once

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>
#include <cstdint>
#include <list>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace medai {

enum class FontRole {
    Small = 0,   // 12pt
    Body,        // 15pt
    BodyBold,    // 15pt bold
    Heading,     // 18pt bold
    Title,       // 24pt bold
    Mono         // 13pt monospace
};

struct WrappedLine {
    std::string text;
    size_t startByte = 0;
    size_t endByte = 0;
};

class SystemFontManager {
public:
    ~SystemFontManager();

    bool init(SDL_Renderer* renderer, float displayScale);
    void setDisplayScale(float displayScale);
    void shutdown();

    void drawText(FontRole role, const std::string& text, float x, float y, SDL_Color color);
    void measureText(FontRole role, const std::string& text, float& outW, float& outH);
    void measureSlice(FontRole role, const char* data, size_t len, float& outW, float& outH);
    float lineHeight(FontRole role);

    std::vector<WrappedLine> wrapText(FontRole role, const std::string& text, float maxWidth);
    size_t hitTestCharOffset(FontRole role, const std::string& lineText, float localX);

    const std::string& activeFontPath() const { return uiFontPath_; }
    bool usingSystemTtf() const { return ttfReady_; }

private:
    struct CacheEntry {
        SDL_Texture* tex = nullptr;
        float w = 0.0f;
        float h = 0.0f;
        std::list<std::string>::iterator lruIt;
    };

    SDL_Renderer* renderer_ = nullptr;
    float scale_ = 1.0f;
    bool ttfReady_ = false;
    bool fcInitialized_ = false;

    std::string uiFontPath_;
    std::string boldFontPath_;
    std::string monoFontPath_;

    TTF_Font* fonts_[6] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};

    std::unordered_map<std::string, CacheEntry> cache_;
    std::list<std::string> lru_;
    std::string keyScratch_;
    static constexpr size_t kMaxCacheEntries = 1024;

    void openFonts();
    void closeFonts();
    void clearCache();
    void resolveSystemFontPaths();
    TTF_Font* getFont(FontRole role);
};

// UTF-8 & text normalization helpers
size_t utf8Prev(const std::string& s, size_t idx);
size_t utf8Next(const std::string& s, size_t idx);
std::string sanitizeDisplayText(std::string_view input);

} // namespace medai
