#include "MemoryStats.hpp"

#include <Arduino.h>
#include <esp_chip_info.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace krax {

uint32_t currentFreeHeap() {
    return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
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
