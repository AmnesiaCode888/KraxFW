#include "MemoryStats.hpp"

#include <Arduino.h>
#include <esp_chip_info.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace krax {

namespace {
LoadStats g_load{};
uint64_t g_accBusyUs = 0;
uint64_t g_accPeriodUs = 0;
uint32_t g_accSamples = 0;
} // namespace

uint32_t currentFreeHeap() {
    return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

void recordLoopTick(uint32_t busyUs, uint32_t periodUs) {
    if (periodUs == 0) return;
    if (busyUs > periodUs) busyUs = periodUs;
    g_accBusyUs += busyUs;
    g_accPeriodUs += periodUs;
    ++g_accSamples;

    // Publish every ~250 ms for stable, flicker-free CPU readout.
    if (g_accPeriodUs >= 250000u && g_accSamples > 0) {
        const uint32_t rawPct = static_cast<uint32_t>((g_accBusyUs * 100u) / g_accPeriodUs);
        const uint8_t clamped = rawPct > 100u ? 100u : static_cast<uint8_t>(rawPct);
        g_load.cpuPct = static_cast<uint8_t>((g_load.cpuPct * 2u + clamped) / 3u);
        g_load.loopBusyUs = static_cast<uint32_t>(g_accBusyUs / g_accSamples);
        g_load.loopPeriodUs = static_cast<uint32_t>(g_accPeriodUs / g_accSamples);
        g_accBusyUs = 0;
        g_accPeriodUs = 0;
        g_accSamples = 0;
    }
}

void recordVmLoad(bool active, uint32_t gasUsed, uint32_t peakGas, uint32_t frameUs, uint8_t loadPct) {
    g_load.vmActive = active;
    g_load.vmGasUsed = gasUsed;
    g_load.vmPeakGas = peakGas;
    g_load.vmFrameUs = frameUs;
    g_load.vmLoadPct = loadPct > 100u ? 100u : loadPct;
}

void clearVmLoad() {
    g_load.vmActive = false;
    g_load.vmLoadPct = 0;
    g_load.vmGasUsed = 0;
    g_load.vmPeakGas = 0;
    g_load.vmFrameUs = 0;
}

const LoadStats& currentLoadStats() {
    return g_load;
}

MemorySnapshot captureMemorySnapshot() {
    MemorySnapshot s{};
    esp_chip_info_t info{};
    esp_chip_info(&info);

    s.freeHeap = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s.totalHeap = heap_caps_get_total_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s.minFreeHeap = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s.maxAllocBlock = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s.flashSize = ESP.getFlashChipSize();
    s.sketchUsed = ESP.getSketchSize();
    s.sketchFree = ESP.getFreeSketchSpace();
    s.cpuFreqMhz = ESP.getCpuFreqMHz();
    s.psramSize = ESP.getPsramSize();
    s.stackFreeBytes = static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t));
    s.chipCores = info.cores;
    s.chipRevision = info.revision;
    s.chipModel = ESP.getChipModel();
    s.uptimeSec = millis() / 1000u;
    return s;
}

} // namespace krax
