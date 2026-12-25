#include "IrTx.hpp"
#include "core/Logger.hpp"
#include <Arduino.h>
#include <driver/rmt.h>

namespace krax {

namespace {
// Arduino's neopixelWrite keeps the first RMT channel after leaving RGB LED.
constexpr rmt_channel_t kRmtCh = RMT_CHANNEL_1;
constexpr uint8_t kClkDiv = 80; // 80 MHz / 80 = 1 MHz (1 tick = 1 us)

} // namespace

bool IrTx::begin(int8_t pin) {
    if (ready_) return true;
    pin_ = pin;

    rmt_config_t cfg{};
    cfg.rmt_mode = RMT_MODE_TX;
    cfg.channel = kRmtCh;
    cfg.gpio_num = static_cast<gpio_num_t>(pin_);
    cfg.clk_div = kClkDiv;
    cfg.mem_block_num = 1;
    cfg.tx_config.loop_en = false;
    cfg.tx_config.carrier_en = true;
    cfg.tx_config.carrier_freq_hz = 38000;
    cfg.tx_config.carrier_duty_percent = 33;
    cfg.tx_config.carrier_level = RMT_CARRIER_LEVEL_HIGH;
    cfg.tx_config.idle_level = RMT_IDLE_LEVEL_LOW;
    cfg.tx_config.idle_output_en = true;

    if (rmt_config(&cfg) != ESP_OK) {
        KRAX_LOGE("IR", "rmt_config failed");
        return false;
    }
    if (rmt_driver_install(kRmtCh, 0, 0) != ESP_OK) {
        KRAX_LOGE("IR", "rmt_driver_install failed");
        return false;
    }
    ready_ = true;
    return true;
}

void IrTx::end() {
    if (!ready_) return;
    rmt_driver_uninstall(kRmtCh);
    pinMode(pin_, OUTPUT);
    digitalWrite(pin_, LOW);
    ready_ = false;
}

bool IrTx::send(ir::Code code, uint8_t frames, bool highPower) {
    if (!ready_) return false;
    rmt_item32_t items[ir::kMaxItems];
    size_t count = 0;
    if (!ir::encode(code, rc5Toggle_, [&](bool first, uint16_t a, bool second, uint16_t b) {
        if (count >= ir::kMaxItems) return;
        auto& item = items[count++];
        item.level0 = first;
        item.duration0 = a;
        item.level1 = second;
        item.duration1 = b;
    })) return false;

    // Carrier counts use the 80 MHz source clock, not the divided 1 MHz tick.
    // highPower uses 50% duty (~+50% average optical power vs 33%) for off-axis/reflected hits.
    const uint16_t period = 80000u / code.carrierKhz();
    const uint16_t high = highPower ? (period / 2) : (period / 3);
    if (rmt_set_tx_carrier(kRmtCh, true, high, period - high, RMT_CARRIER_LEVEL_HIGH) != ESP_OK) return false;

    // Sony SIRC12/15 already pack 3 frames inside encode().
    const bool isSony = (code.protocol == ir::Protocol::Sony || code.protocol == ir::Protocol::Sony15);
    const uint8_t repeats = isSony ? 1 : (frames < 1 ? 1 : (frames > 3 ? 3 : frames));
    for (uint8_t f = 0; f < repeats; ++f) {
        if (f > 0) delay(highPower ? 28 : 36);
        if (rmt_write_items(kRmtCh, items, count, true) != ESP_OK) return false;
    }
    // Toggle RC5 once per logical keypress so repeated frames never double-toggle.
    if (code.protocol == ir::Protocol::Rc5) rc5Toggle_ = !rc5Toggle_;
    return true;
}

} // namespace krax
