#include "ai/GgufInspector.hpp"
#include "core/PathUtf8.hpp"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <vector>

namespace medai {

namespace {

enum class GgufType : uint32_t {
    UINT8   = 0,
    INT8    = 1,
    UINT16  = 2,
    INT16   = 3,
    UINT32  = 4,
    INT32   = 5,
    FLOAT32 = 6,
    BOOL    = 7,
    STRING  = 8,
    ARRAY   = 9,
    UINT64  = 10,
    INT64   = 11,
    FLOAT64 = 12
};

template <typename T>
bool readVal(std::ifstream& in, T& out) {
    return static_cast<bool>(in.read(reinterpret_cast<char*>(&out), sizeof(T)));
}

bool readStr(std::ifstream& in, std::string& out, uint64_t maxLen = 1024 * 1024) {
    uint64_t len = 0;
    if (!readVal(in, len) || len > maxLen) return false;
    out.resize(static_cast<size_t>(len));
    if (len == 0) return true;
    return static_cast<bool>(in.read(out.data(), static_cast<std::streamsize>(len)));
}

bool skipValue(std::ifstream& in, uint32_t typeId, int depth = 0) {
    if (depth > 8) return false;
    switch (static_cast<GgufType>(typeId)) {
        case GgufType::UINT8:
        case GgufType::INT8:
        case GgufType::BOOL:
            in.seekg(1, std::ios::cur);
            return static_cast<bool>(in);
        case GgufType::UINT16:
        case GgufType::INT16:
            in.seekg(2, std::ios::cur);
            return static_cast<bool>(in);
        case GgufType::UINT32:
        case GgufType::INT32:
        case GgufType::FLOAT32:
            in.seekg(4, std::ios::cur);
            return static_cast<bool>(in);
        case GgufType::UINT64:
        case GgufType::INT64:
        case GgufType::FLOAT64:
            in.seekg(8, std::ios::cur);
            return static_cast<bool>(in);
        case GgufType::STRING: {
            uint64_t len = 0;
            if (!readVal(in, len) || len > 64ULL * 1024ULL * 1024ULL) return false;
            in.seekg(static_cast<std::streamoff>(len), std::ios::cur);
            return static_cast<bool>(in);
        }
        case GgufType::ARRAY: {
            uint32_t elemType = 0;
            uint64_t count = 0;
            if (!readVal(in, elemType) || !readVal(in, count)) return false;
            if (count > 2000000ULL) return false;
            // Fast skip for primitive arrays
            uint64_t elemSize = 0;
            switch (static_cast<GgufType>(elemType)) {
                case GgufType::UINT8:
                case GgufType::INT8:
                case GgufType::BOOL:    elemSize = 1; break;
                case GgufType::UINT16:
                case GgufType::INT16:   elemSize = 2; break;
                case GgufType::UINT32:
                case GgufType::INT32:
                case GgufType::FLOAT32: elemSize = 4; break;
                case GgufType::UINT64:
                case GgufType::INT64:
                case GgufType::FLOAT64: elemSize = 8; break;
                default: break;
            }
            if (elemSize > 0) {
                in.seekg(static_cast<std::streamoff>(count * elemSize), std::ios::cur);
                return static_cast<bool>(in);
            }
            for (uint64_t i = 0; i < count; ++i) {
                if (!skipValue(in, elemType, depth + 1)) return false;
            }
            return true;
        }
        default:
            return false;
    }
}

std::string inferQuantFromFilename(const std::string& path) {
    std::string upper = pathToUtf8(pathFromUtf8(path).filename());
    for (char& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    const char* tags[] = {"Q4_K_M", "Q4_K_S", "Q5_K_M", "Q5_K_S", "Q6_K", "Q8_0", "Q4_0", "Q3_K_M", "Q2_K", "IQ4_XS", "F16", "BF16"};
    for (const char* tag : tags) {
        if (upper.find(tag) != std::string::npos) return tag;
    }
    return "GGUF";
}

} // namespace

GgufMetadata inspectGgufFile(const std::string& path) {
    GgufMetadata meta;
    std::error_code ec;
    auto fsPath = pathFromUtf8(path);
    meta.fileSizeBytes = std::filesystem::file_size(fsPath, ec);
    meta.quantizationLabel = inferQuantFromFilename(path);

    std::ifstream in(fsPath, std::ios::binary);
    if (!in.is_open()) return meta;

    char magic[4] = {};
    if (!in.read(magic, 4)) return meta;
    if (magic[0] != 'G' || magic[1] != 'G' || magic[2] != 'U' || magic[3] != 'F') {
        return meta;
    }

    if (!readVal(in, meta.version)) return meta;
    if (meta.version < 2 || meta.version > 3) return meta;
    if (!readVal(in, meta.tensorCount)) return meta;
    if (!readVal(in, meta.kvCount)) return meta;

    meta.valid = true;

    const uint64_t maxKvScan = std::min<uint64_t>(meta.kvCount, 256);
    for (uint64_t i = 0; i < maxKvScan; ++i) {
        std::string key;
        uint32_t vtype = 0;
        if (!readStr(in, key, 4096) || !readVal(in, vtype)) break;

        if (key == "general.architecture" && vtype == static_cast<uint32_t>(GgufType::STRING)) {
            if (!readStr(in, meta.architecture, 256)) break;
        } else if (key == "general.name" && vtype == static_cast<uint32_t>(GgufType::STRING)) {
            if (!readStr(in, meta.modelName, 512)) break;
        } else if (key.ends_with(".context_length") && vtype == static_cast<uint32_t>(GgufType::UINT32)) {
            uint32_t ctx = 0;
            if (!readVal(in, ctx)) break;
            meta.contextLength = ctx;
        } else {
            if (!skipValue(in, vtype)) break;
        }
    }

    if (meta.modelName.empty()) {
        meta.modelName = pathToUtf8(fsPath.stem());
    }
    return meta;
}

} // namespace medai
