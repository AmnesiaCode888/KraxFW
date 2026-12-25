#include "app/AppKernel.hpp"
#include "core/Logger.hpp"
#include <Arduino.h>

// Reduce Arduino loopTask stack from 8 KB to 6 KB now that TLS/HTTPClient are gone
// (matches Arduino.h / cores/esp32/main.cpp C++ linkage).
size_t getArduinoLoopTaskStackSize() { return 6144; }

static krax::AppKernel g_kernel;
static bool g_bootOk = false;

void setup() {
    Serial.setRxBufferSize(1024);
    Serial.enableReboot(false);
    Serial.begin(115200);
    // Wait briefly for USB-CDC host without stalling battery-only boot
    const uint32_t start = millis();
    while (!Serial && (millis() - start) < 400u) {
        delay(10);
    }

    g_bootOk = g_kernel.begin();
    if (!g_bootOk) {
        KRAX_LOGE("MAIN", "Kernel boot failed, halting loop");
    }
}

void loop() {
    if (!g_bootOk) {
        delay(1000);
        return;
    }
    g_kernel.tick();
}
