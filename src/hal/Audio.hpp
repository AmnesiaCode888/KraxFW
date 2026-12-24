#pragma once

#include "I2cBus.hpp"
#include <cstdint>

namespace krax {

// Lazy ES8311 + I2S_NUM_0 TX-only speaker driver for proximity Geiger tones.
// Uses zero DMA RAM and zero idle power until begin() is called.
class Audio {
public:
    bool begin(I2cBus& bus, uint8_t volumePct = 65);
    void end();

    bool ready() const { return active_; }
    void setVolume(uint8_t volumePct);
    uint8_t volume() const { return volumePct_; }

    // Plays a short enveloped sine tone (non-blocking into DMA up to ~48 ms).
    void playTone(uint16_t freqHz, uint16_t durationMs);
    void tick(uint32_t nowMs);

private:
    bool initCodec();
    void writeSilence(uint16_t frames);
    static uint8_t volumeToReg(uint8_t pct);

    I2cBus* bus_ = nullptr;
    bool active_ = false;
    bool needsSilence_ = false;
    uint8_t volumePct_ = 65;
    uint32_t toneEndMs_ = 0;
};

} // namespace krax
