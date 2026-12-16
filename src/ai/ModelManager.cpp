#include "ai/ModelManager.hpp"
#include "core/PathUtf8.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

namespace medai {

void ModelManager::init(const std::string& baseDir) {
    baseDir_ = baseDir;
    std::error_code ec;
    fs::path basePath = pathFromUtf8(baseDir_);
    fs::path exeModels = basePath / "models";
    fs::create_directories(exeModels, ec);
    modelsDir_ = pathToUtf8(exeModels);

    for (const auto& rel : {basePath / ".." / "models", basePath / ".." / ".." / "models"}) {
        fs::path cand = fs::weakly_canonical(rel, ec);
        if (!ec && fs::exists(cand, ec) && fs::is_directory(cand, ec)) {
            int cnt = 0;
            std::string candUtf8 = pathToUtf8(cand);
            char** g = SDL_GlobDirectory(candUtf8.c_str(), "*.gguf", SDL_GLOB_CASEINSENSITIVE, &cnt);
            if (g) SDL_free(g);
            if (cnt > 0) {
                modelsDir_ = std::move(candUtf8);
                break;
            }
        }
    }

    refresh();
}

void ModelManager::scanDirectory(const std::string& dir) {
    if (dir.empty()) return;
    std::error_code ec;
    if (!fs::exists(pathFromUtf8(dir), ec)) return;

    int count = 0;
    char** files = SDL_GlobDirectory(dir.c_str(), "*.gguf", SDL_GLOB_CASEINSENSITIVE, &count);
    if (!files) return;

    for (int i = 0; i < count; ++i) {
        if (!files[i]) continue;
        std::string fname(files[i]);
        if (fname.ends_with(".part")) continue;

        fs::path full = pathFromUtf8(dir) / pathFromUtf8(fname);
        if (!fs::is_regular_file(full, ec)) continue;

        std::string baseName = pathToUtf8(full.filename());
        bool dup = std::any_of(models_.begin(), models_.end(), [&](const DiscoveredModel& m) {
            return m.filename == baseName;
        });
        if (dup) continue;

        std::string fullStr = pathToUtf8(full);
        GgufMetadata meta = inspectGgufFile(fullStr);
        if (!meta.valid) continue;

        DiscoveredModel dm;
        dm.filename = std::move(baseName);
        dm.fullPath = std::move(fullStr);
        dm.meta = std::move(meta);
        models_.push_back(std::move(dm));
    }
    SDL_free(files);
}

void ModelManager::refresh() {
    models_.clear();
    scanDirectory(modelsDir_);

    std::error_code ec;
    fs::path basePath = pathFromUtf8(baseDir_);
    const std::vector<fs::path> fallbacks = {
        basePath / "models",
        basePath / ".." / "models",
        basePath / ".." / ".." / "models",
        fs::absolute(pathFromUtf8("models"), ec)
    };

    for (const auto& cand : fallbacks) {
        std::error_code cec;
        if (cand.empty() || !fs::exists(cand, cec)) continue;
        fs::path canon = fs::weakly_canonical(cand, cec);
        std::string dirStr = cec ? pathToUtf8(cand) : pathToUtf8(canon);
        if (dirStr != modelsDir_) {
            scanDirectory(dirStr);
        }
    }

    std::sort(models_.begin(), models_.end(), [](const DiscoveredModel& a, const DiscoveredModel& b) {
        return a.filename < b.filename;
    });
}

int ModelManager::findIndexByFilename(const std::string& name) const {
    for (size_t i = 0; i < models_.size(); ++i) {
        if (models_[i].filename == name) return static_cast<int>(i);
    }
    return -1;
}

} // namespace medai
