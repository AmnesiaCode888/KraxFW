#include "Display.hpp"
#include "BoardPins.hpp"
#include "core/Logger.hpp"
#include <Arduino.h>

namespace krax {

const uint8_t* CardputerST7789::getInitCommands(uint8_t listno) const {
    static constexpr uint8_t kList0[] = {
        CMD_PORCTRL,  5, 0x0C, 0x0C, 0x00, 0x33, 0x33,
        CMD_GCTRL,    1, 0x35,
        CMD_VCOMS,    1, 0x28,
        CMD_LCMCTRL,  1, 0x0C,
        CMD_VDVVRHEN, 2, 0x01, 0xFF,
        CMD_VRHS,     1, 0x10,
        CMD_VDVSET,   1, 0x20,
        CMD_FRCTR2,   1, 0x0F, // 60 Hz
        CMD_PWCTRL1,  2, 0xA4, 0xA1,
        CMD_RAMCTRL,  2, 0x00, 0xC0,
        CMD_PVGAMCTRL, 14, 0xD0, 0x00, 0x02, 0x07, 0x0A, 0x28, 0x32,
                           0x44, 0x42, 0x06, 0x0E, 0x12, 0x14, 0x17,
        CMD_NVGAMCTRL, 14, 0xD0, 0x00, 0x02, 0x07, 0x0A, 0x28, 0x31,
                           0x54, 0x47, 0x0E, 0x1C, 0x17, 0x1B, 0x1E,
        CMD_SLPOUT, CMD_INIT_DELAY, 130,
        CMD_IDMOFF, 0,
        CMD_DISPON, 0,
        0xFF, 0xFF,
    };
    return listno == 0 ? kList0 : nullptr;
}

CardputerPanel::CardputerPanel() {
    {
        auto cfg = bus_.config();
        // Match verified M5GFX Cardputer-Adv config (SPI3_HOST for LCD; SD/RF uses SPI2_HOST)
        cfg.spi_host = SPI3_HOST;
        cfg.spi_mode = 0;
        cfg.freq_write = 40000000;
        cfg.freq_read = 16000000;
        cfg.spi_3wire = true;
        cfg.use_lock = true;
        cfg.dma_channel = SPI_DMA_CH_AUTO;
        cfg.pin_sclk = BoardPins::kLcdSclk;
        cfg.pin_mosi = BoardPins::kLcdMosi;
        cfg.pin_miso = BoardPins::kLcdMiso;
        cfg.pin_dc = BoardPins::kLcdDc;
        bus_.config(cfg);
        panel_.setBus(&bus_);
    }

    {
        auto cfg = panel_.config();
        cfg.pin_cs = BoardPins::kLcdCs;
        cfg.pin_rst = BoardPins::kLcdRst;
        cfg.pin_busy = -1;
        cfg.memory_width = 240;
        cfg.memory_height = 320;
        cfg.panel_width = 135;
        cfg.panel_height = 240;
        cfg.offset_x = 52;
        cfg.offset_y = 40;
        cfg.offset_rotation = 0;
        // ST7789V2 RAMRD: 16 dummy clocks, verified against RGB565 strip data.
        cfg.dummy_read_pixel = 16;
        cfg.dummy_read_bits = 1;
        cfg.readable = true;
        cfg.invert = true;
        cfg.rgb_order = false;
        cfg.dlen_16bit = false;
        cfg.bus_shared = false;
        panel_.config(cfg);
    }

    {
        auto cfg = light_.config();
        cfg.pin_bl = BoardPins::kLcdBl;
        cfg.invert = false;
        // Verified M5GFX Cardputer-Adv backlight PWM parameters
        cfg.freq = 256;
        cfg.offset = 16;
        cfg.pwm_channel = 7;
        light_.config(cfg);
        panel_.setLight(&light_);
    }

    setPanel(&panel_);
}

static uint8_t pctToPwm(uint8_t pct) {
    if (pct == 0) return 0;
    if (pct > 100) pct = 100;
    return static_cast<uint8_t>((static_cast<uint16_t>(pct) * 255u + 50u) / 100u);
}

bool Display::begin(uint8_t brightnessPct) {
    if (!lcd_.init()) {
        KRAX_LOGE("LCD", "lcd_.init() failed");
        return false;
    }
    lcd_.setRotation(1); // 240x135 landscape matching keyboard orientation
    lcd_.setColorDepth(16);
    lcd_.fillScreen(0x0000);
    brightnessPct_ = brightnessPct < 15 ? 15 : (brightnessPct > 100 ? 100 : brightnessPct);
    dimmed_ = false;
    const uint8_t pwm = pctToPwm(brightnessPct_);
    lcd_.setBrightness(pwm);

    const uint32_t blDuty = ledcRead(7);
    const uint32_t blFreq = ledcReadFreq(7);
    if (blFreq == 0) {
        // Failsafe: never leave GPIO38 dark if LEDC failed to attach
        pinMode(BoardPins::kLcdBl, OUTPUT);
        digitalWrite(BoardPins::kLcdBl, HIGH);
        KRAX_LOGW("LCD", "LEDC freq=0, forced G%d HIGH", BoardPins::kLcdBl);
    }

    uint32_t rddid = 0;
    uint32_t rddst = 0;
    if (auto* pnl = lcd_.getPanel()) {
        lcd_.startWrite();
        rddid = pnl->readCommand(0x04, 0, 4);
        rddst = pnl->readCommand(0x09, 0, 4);
        lcd_.endWrite();
    }
    KRAX_LOGI("LCD", "%dx%d RDDID=0x%08lX RDDST=0x%08lX",
               lcd_.width(), lcd_.height(),
               static_cast<unsigned long>(rddid),
               static_cast<unsigned long>(rddst));
    KRAX_LOGI("LCD", "BL pwm=%u duty=%lu freq=%luHz",
               pwm,
               static_cast<unsigned long>(blDuty),
               static_cast<unsigned long>(blFreq));
    return true;
}

void Display::setBrightness(uint8_t percent) {
    if (percent < 15) percent = 15;
    if (percent > 100) percent = 100;
    brightnessPct_ = percent;
    if (!dimmed_ && !sleeping_) {
        lcd_.setBrightness(pctToPwm(brightnessPct_));
    }
}

void Display::setDimmed(bool dim) {
    if (dimmed_ == dim) return;
    dimmed_ = dim;
    if (sleeping_) return;
    const uint8_t fullPwm = pctToPwm(brightnessPct_);
    // Never brighten a screen that is already configured dimmer than kDimPwm.
    const uint8_t target = dim ? (fullPwm < 55 ? fullPwm : 55) : fullPwm;
    lcd_.setBrightness(target);
}

void Display::sleep() {
    if (sleeping_) return;
    sleeping_ = true;
    lcd_.setBrightness(0);
    lcd_.sleep();
}

void Display::wakeup() {
    if (!sleeping_) return;
    sleeping_ = false;
    dimmed_ = false;
    lcd_.wakeup();
    lcd_.setBrightness(pctToPwm(brightnessPct_));
}

} // namespace krax
