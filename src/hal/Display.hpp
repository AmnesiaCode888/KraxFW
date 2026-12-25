#pragma once

#include <LovyanGFX.hpp>
#include <cstdint>

namespace krax {

// ST7789V2 panel with explicit PORCTRL/FRCTR2 commands matching M5GFX 0.2.15
// (LovyanGFX 1.3.2 removed those two registers from its generic Panel_ST7789 list).
class CardputerST7789 : public lgfx::Panel_ST7789 {
protected:
    const uint8_t* getInitCommands(uint8_t listno) const override;
};

// Minimal LovyanGFX device binding for Cardputer-Adv ST7789V2 (zero M5Unified overhead).
class CardputerPanel : public lgfx::LGFX_Device {
public:
    CardputerPanel();

private:
    CardputerST7789 panel_;
    lgfx::Bus_SPI bus_;
    lgfx::Light_PWM light_;
};

class Display {
public:
    bool begin(uint8_t brightnessPct);

    CardputerPanel& gfx() { return lcd_; }
    const CardputerPanel& gfx() const { return lcd_; }

    void setBrightness(uint8_t percent);
    uint8_t brightness() const { return brightnessPct_; }
    void setDimmed(bool dim);
    bool isDimmed() const { return dimmed_; }
    void sleep();
    void wakeup();
    bool isSleeping() const { return sleeping_; }

private:
    CardputerPanel lcd_;
    uint8_t brightnessPct_ = 85;
    bool dimmed_ = false;
    bool sleeping_ = false;
};

} // namespace krax
