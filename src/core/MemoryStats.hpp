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

struct LoadStats {
    uint8_t cpuPct = 0;         // Smoothed main-loop busy % (0..100)
    uint32_t loopBusyUs = 0;    // Average active work per tick (us)
    uint32_t loopPeriodUs = 0;  // Average total tick period (us)
    bool vmActive = false;
    uint8_t vmLoadPct = 0;      // Max of VM gas % and frame-budget % (0..100)
    uint32_t vmGasUsed = 0;     // Last hook gas used
    uint32_t vmPeakGas = 0;     // Peak hook gas since addon launch
    uint32_t vmFrameUs = 0;     // Last VM tick/draw execution time (us)
};

MemorySnapshot captureMemorySnapshot();
uint32_t currentFreeHeap();

void recordLoopTick(uint32_t busyUs, uint32_t periodUs);
void recordVmLoad(bool active, uint32_t gasUsed, uint32_t peakGas, uint32_t frameUs, uint8_t loadPct);
void clearVmLoad();
const LoadStats& currentLoadStats();

} // namespace krax
