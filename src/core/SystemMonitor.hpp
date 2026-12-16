#pragma once

#include <cstdint>
#include <string>

namespace medai {

struct MemorySnapshot {
    uint64_t processRssBytes = 0;
    uint64_t systemTotalBytes = 0;
};

MemorySnapshot querySystemMemory();
std::string formatBytes(uint64_t bytes);

} // namespace medai
