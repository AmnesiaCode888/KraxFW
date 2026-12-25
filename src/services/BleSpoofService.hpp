#pragma once

#include <cstddef>
#include <cstdint>

namespace krax {

enum class BleSpoofProfile : uint8_t {
    Apple = 0,
    Android,
};

// Clean service facade encapsulating NimBLE headphone popup advertising.
class BleSpoofService {
public:
    bool start(BleSpoofProfile profile, uint8_t batteryPct, uint8_t androidModel);
    void stop();
    bool isRunning() const;

    bool apply(BleSpoofProfile profile, uint8_t batteryPct, uint8_t androidModel);
    bool rotate(BleSpoofProfile profile, uint8_t batteryPct, uint8_t androidModel);

    uint16_t ticks() const { return ticks_; }
    const char* activeModelName(BleSpoofProfile profile, uint8_t androidModel) const;
    const char* androidModelLabel(uint8_t androidModel) const;
    static uint8_t androidModelCount();

private:
    bool active_ = false;
    uint8_t modelIdx_ = 0;
    uint16_t ticks_ = 0;
};

} // namespace krax
