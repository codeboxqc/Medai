#include "core/SystemMonitor.hpp"
#include <SDL3/SDL.h>
#include <cstdio>

#if defined(_WIN32)
    #include <windows.h>
    #include <psapi.h>
#elif defined(__APPLE__)
    #include <mach/mach.h>
    #include <unistd.h>
#else
    #include <fstream>
    #include <unistd.h>
#endif

namespace medai {

MemorySnapshot querySystemMemory() {
    MemorySnapshot snap;
    snap.systemTotalBytes = static_cast<uint64_t>(SDL_GetSystemRAM()) * 1024ULL * 1024ULL;

#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(),
                             reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc),
                             sizeof(pmc))) {
        snap.processRssBytes = static_cast<uint64_t>(pmc.WorkingSetSize);
    }
#elif defined(__APPLE__)
    mach_task_basic_info info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                  reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS) {
        snap.processRssBytes = static_cast<uint64_t>(info.resident_size);
    }
#else
    std::ifstream statm("/proc/self/statm");
    uint64_t sizePages = 0;
    uint64_t rssPages = 0;
    if (statm >> sizePages >> rssPages) {
        long pageSize = sysconf(_SC_PAGESIZE);
        if (pageSize > 0) {
            snap.processRssBytes = rssPages * static_cast<uint64_t>(pageSize);
        }
    }
#endif
    return snap;
}

std::string formatBytes(uint64_t bytes) {
    char buf[64];
    double d = static_cast<double>(bytes);
    if (bytes >= 1024ULL * 1024ULL * 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.2f GB", d / (1024.0 * 1024.0 * 1024.0));
    } else if (bytes >= 1024ULL * 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f MB", d / (1024.0 * 1024.0));
    } else if (bytes >= 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", d / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return buf;
}

} // namespace medai
