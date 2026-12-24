#include "app/AppKernel.hpp"
#include "core/Logger.hpp"
#include <Arduino.h>

static krax::AppKernel g_kernel;

void setup() {
    Serial.begin(115200);
    // Wait briefly for USB-CDC host without stalling battery-only boot
    const uint32_t start = millis();
    while (!Serial && (millis() - start) < 400u) {
        delay(10);
    }

    if (!g_kernel.begin()) {
        KRAX_LOGE("MAIN", "Kernel boot failed, halting loop");
    }
}

void loop() {
    g_kernel.tick();
}
