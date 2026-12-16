#pragma once

#include <cstdint>
#include <string>

namespace medai {

struct GgufMetadata {
    bool valid = false;
    uint32_t version = 0;
    uint64_t tensorCount = 0;
    uint64_t kvCount = 0;
    uint64_t fileSizeBytes = 0;
    std::string architecture = "unknown";
    std::string modelName;
    std::string quantizationLabel = "GGUF";
    uint32_t contextLength = 0;
};

GgufMetadata inspectGgufFile(const std::string& path);

} // namespace medai
