#pragma once

#include "core/IrModel.hpp"

namespace krax {

// Cardputer-Adv infrared transmitter backed by ESP32-S3 hardware RMT.
class IrTx {
public:
    bool begin(int8_t pin = 44);
    void end();

    bool send(ir::Code code, uint8_t frames = 1, bool highPower = false);
    bool isReady() const { return ready_; }

private:
    bool ready_ = false;
    bool rc5Toggle_ = false;
    int8_t pin_ = 44;
};

} // namespace krax
