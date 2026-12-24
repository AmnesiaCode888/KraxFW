#pragma once

#include <cstdint>

namespace krax {

struct MemorySnapshot {
    uint32_t freeHeap = 0;
    uint32_t totalHeap = 0;
    uint32_t minFreeHeap = 0;
    uint32_t maxAllocBlock = 0;
    uint32_t flashSize = 0;
    uint32_t sketchUsed = 0;
    uint32_t sketchFree = 0;
    uint32_t cpuFreqMhz = 0;
    uint32_t psramSize = 0;
    uint32_t stackFreeBytes = 0;
    uint8_t chipCores = 0;
    uint8_t chipRevision = 0;
    const char* chipModel = "";
    uint32_t uptimeSec = 0;
};

MemorySnapshot captureMemorySnapshot();
uint32_t currentFreeHeap();

} // namespace krax
