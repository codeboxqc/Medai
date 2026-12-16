#pragma once

#include "ai/GgufInspector.hpp"
#include <string>
#include <vector>

namespace medai {

struct DiscoveredModel {
    std::string filename;
    std::string fullPath;
    GgufMetadata meta;
};

class ModelManager {
public:
    void init(const std::string& baseDir);
    void refresh();

    const std::vector<DiscoveredModel>& models() const { return models_; }
    const std::string& modelsDirectory() const { return modelsDir_; }
    int findIndexByFilename(const std::string& name) const;

private:
    std::string baseDir_;
    std::string modelsDir_;
    std::vector<DiscoveredModel> models_;

    void scanDirectory(const std::string& dir);
};

} // namespace medai
