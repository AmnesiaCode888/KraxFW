#include "Icons.hpp"
#include "Layout.hpp"
#include <cstring>

namespace krax::ui {

// A compact 34x26 version of the Home mascot for secondary screens.
void drawByteMini(BandPainter& p, const Theme& t, int x, int y, ByteMood mood, uint8_t frame) {
    if (!p.intersects(y - 13, 26)) return;
    const bool sleep = mood == ByteMood::Sleep;
    const bool smile = mood == ByteMood::Happy;
    const auto body = t.accent;
    p.fillRect(x - 9, y - 7, 18, 15, body);
    p.fillRect(x - 12, y - 4, 24, 9, body);
    for (int side : {-1, 1}) {
        p.fillRect(x + side * 4 - 2, y - 10, 4, 3, body);
        p.fillRect(x + side * 7 - 2, y - 13, 4, 3, t.accentBright);
        const int eye = x + side * 5 - 2;
        if (sleep || frame == 10) p.fillRect(eye, y, 4, 1, t.onAccent);
        else if (smile) {
            p.fillRect(eye, y - 2, 4, 2, t.onAccent);
            p.fillRect(eye, y, 1, 1, t.onAccent);
            p.fillRect(eye + 3, y, 1, 1, t.onAccent);
        } else p.fillRect(eye + 1, y - 3, 3, side == 1 && mood == ByteMood::Curious ? 3 : 5, t.onAccent);
        const int hand = x + side * 14;
        const int hy = y + (sleep ? 4 : smile ? -3 : frame % 4 < 2 ? 0 : 2);
        p.fillRect(hand - 3, hy, 6, 3, body);
        p.fillRect(hand - 3, hy - 3, 2, 3, body);
        p.fillRect(hand + 1, hy - 3, 2, 3, body);
        p.fillRect(x + side * 5 - 2, y + 8, 4, 4, body);
        p.fillRect(x + side * 7 - 3, y + 10, 6, 2, body);
    }
    p.fillRect(x - 2, y + 4, 4, 1, t.onAccent);
    if (smile) {
        p.drawPixel(x - 3, y + 3, t.onAccent);
        p.drawPixel(x + 2, y + 3, t.onAccent);
    }
}

// One bit per pixel. Scale whole runs so the large and small silhouettes match.
static constexpr uint16_t kCategoryPixels[][13] = {
    { // WiFi
        0b0000000000000,
        0b0000111110000,
        0b0011111111100,
        0b0111000001110,
        0b1100111110011,
        0b1001111111001,
        0b0011000001100,
        0b0010011100100,
        0b0000111110000,
        0b0000100010000,
        0b0000001000000,
        0b0000011100000,
        0b0000001000000,
    },
    { // BLE
        0b0000011000000,
        0b0000011100000,
        0b0000010110000,
        0b0010010011000,
        0b0011010110000,
        0b0001111100000,
        0b0000111000000,
        0b0001111100000,
        0b0011010110000,
        0b0010010011000,
        0b0000010110000,
        0b0000011100000,
        0b0000011000000,
    },
    { // Remote
        0b0000000000000,
        0b0111111111110,
        0b1100000000011,
        0b1001100000001,
        0b1000110000001,
        0b1001101111001,
        0b1100000000011,
        0b0111111111110,
        0b0000011100000,
        0b0001111111000,
        0b0000000000000,
        0b0111111111110,
        0b0000000000000,
    },
    { // System
        0b0000011100000,
        0b0010011100100,
        0b0111111111110,
        0b0011100011100,
        0b0011001001100,
        0b1110011100111,
        0b1110111110111,
        0b1110011100111,
        0b0011001001100,
        0b0011100011100,
        0b0111111111110,
        0b0010011100100,
        0b0000011100000,
    },
    { // Signals
        0b0000001000000,
        0b0000000110000,
        0b0000100011000,
        0b0000011001100,
        0b0111001100110,
        0b1111100110011,
        0b1111100110011,
        0b1111100110011,
        0b0111001100110,
        0b0000011001100,
        0b0000100011000,
        0b0000000110000,
        0b0000001000000,
    },
    { // Add-ons
        0b0001001001000,
        0b0001001001000,
        0b0011111111100,
        0b1110000000111,
        0b0010111110100,
        0b0010100010100,
        0b1110100010111,
        0b0010100010100,
        0b0010111110100,
        0b1110000000111,
        0b0011111111100,
        0b0001001001000,
        0b0001001001000,
    },
};
static_assert(sizeof(kCategoryPixels) / sizeof(kCategoryPixels[0]) == kCategoryCount);

void drawCategoryIcon(BandPainter& p, Category cat, int16_t cx, int16_t cy,
                      uint16_t color, uint8_t scale) {
    const auto index = static_cast<size_t>(cat);
    const int16_t size = scale >= 4 ? 4 : scale ? scale : 1;
    const int16_t left = cx - 13 * size / 2;
    const int16_t top = cy - 13 * size / 2;
    if (index >= kCategoryCount || !p.intersects(top, 13 * size)) return;
    for (int y = 0; y < 13; ++y) {
        if (!p.intersects(top + y * size, size)) continue;
        const uint16_t bits = kCategoryPixels[index][y];
        int start = -1;
        for (int x = 0; x <= 13; ++x) {
            if (x < 13 && (bits & (0x1000u >> x))) {
                if (start < 0) start = x;
            } else if (start >= 0) {
                p.fillRect(left + start * size, top + y * size, (x - start) * size, size, color);
                start = -1;
            }
        }
    }
}

void drawModuleIcon(BandPainter& p, ModuleIcon icon, int16_t cx, int16_t cy, uint16_t col) {
    if (!p.intersects(static_cast<int16_t>(cy - 7), 14)) return;

    switch (icon) {
        case ModuleIcon::WifiScan:
            p.drawArc(cx, static_cast<int16_t>(cy + 3), 6, 5, 224.0f, 316.0f, col);
            p.drawArc(cx, static_cast<int16_t>(cy + 3), 3, 2, 224.0f, 316.0f, col);
            p.fillCircle(cx, static_cast<int16_t>(cy + 3), 1, col);
            return;
        case ModuleIcon::WifiLan:
            p.fillRoundRect(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy - 5), 5, 3, 1, col);
            p.drawVLine(cx, static_cast<int16_t>(cy - 2), 3, col);
            p.drawHLine(static_cast<int16_t>(cx - 4), static_cast<int16_t>(cy + 1), 9, col);
            p.drawVLine(static_cast<int16_t>(cx - 4), static_cast<int16_t>(cy + 1), 2, col);
            p.drawVLine(static_cast<int16_t>(cx + 4), static_cast<int16_t>(cy + 1), 2, col);
            p.fillRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy + 3), 3, 3, col);
            p.fillRect(static_cast<int16_t>(cx + 3), static_cast<int16_t>(cy + 3), 3, 3, col);
            return;
        case ModuleIcon::Radar:
            p.drawCircle(cx, cy, 4, col);
            p.fillCircle(cx, cy, 1, col);
            p.drawVLine(cx, static_cast<int16_t>(cy - 6), 2, col);
            p.drawVLine(cx, static_cast<int16_t>(cy + 5), 2, col);
            p.drawHLine(static_cast<int16_t>(cx - 6), cy, 2, col);
            p.drawHLine(static_cast<int16_t>(cx + 5), cy, 2, col);
            return;
        case ModuleIcon::Channels:
            p.fillRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy), 2, 5, col);
            p.fillRect(static_cast<int16_t>(cx - 1), static_cast<int16_t>(cy - 4), 2, 9, col);
            p.fillRect(static_cast<int16_t>(cx + 3), static_cast<int16_t>(cy - 2), 2, 7, col);
            return;
        case ModuleIcon::Waveform:
            p.drawLine(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy + 2),
                       static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy - 3), col);
            p.drawLine(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy - 3),
                       static_cast<int16_t>(cx + 1), static_cast<int16_t>(cy + 3), col);
            p.drawLine(static_cast<int16_t>(cx + 1), static_cast<int16_t>(cy + 3),
                       static_cast<int16_t>(cx + 5), static_cast<int16_t>(cy - 4), col);
            p.fillCircle(static_cast<int16_t>(cx + 5), static_cast<int16_t>(cy - 4), 1, col);
            return;
        case ModuleIcon::Info:
            p.drawCircle(cx, cy, 5, col);
            p.fillRect(cx, static_cast<int16_t>(cy - 3), 1, 1, col);
            p.drawVLine(cx, static_cast<int16_t>(cy - 1), 4, col);
            return;
        case ModuleIcon::Ble:
            drawCategoryIcon(p, Category::Ble, cx, cy, col, 1);
            return;
        case ModuleIcon::Bars:
            p.fillRoundRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy - 4), 10, 2, 1, col);
            p.fillRoundRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy - 1), 7, 2, 1, col);
            p.fillRoundRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy + 2), 4, 2, 1, col);
            return;
        case ModuleIcon::Sliders:
            p.drawHLine(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy - 2), 11, col);
            p.fillCircle(static_cast<int16_t>(cx + 2), static_cast<int16_t>(cy - 2), 2, col);
            p.drawHLine(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy + 3), 11, col);
            p.fillCircle(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy + 3), 2, col);
            return;
        case ModuleIcon::Battery:
            p.drawRoundRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy - 3), 10, 7, 1, col);
            p.fillRect(static_cast<int16_t>(cx + 5), static_cast<int16_t>(cy - 1), 1, 3, col);
            p.fillRect(static_cast<int16_t>(cx - 3), static_cast<int16_t>(cy - 1), 5, 3, col);
            return;
        case ModuleIcon::Chip:
            p.drawRect(static_cast<int16_t>(cx - 3), static_cast<int16_t>(cy - 3), 7, 7, col);
            p.fillRect(static_cast<int16_t>(cx - 1), static_cast<int16_t>(cy - 1), 3, 3, col);
            p.drawVLine(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy - 5), 2, col);
            p.drawVLine(static_cast<int16_t>(cx + 2), static_cast<int16_t>(cy - 5), 2, col);
            p.drawVLine(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy + 4), 2, col);
            p.drawVLine(static_cast<int16_t>(cx + 2), static_cast<int16_t>(cy + 4), 2, col);
            return;
        case ModuleIcon::PowerIr:
            p.drawArc(cx, cy, 5, 4, 305.0f, 235.0f, col);
            p.drawVLine(cx, static_cast<int16_t>(cy - 6), 5, col);
            return;
        case ModuleIcon::LedBulb:
            p.fillCircle(cx, static_cast<int16_t>(cy - 1), 3, col);
            p.drawHLine(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy + 4), 5, col);
            p.drawVLine(cx, static_cast<int16_t>(cy - 6), 1, col);
            p.drawHLine(static_cast<int16_t>(cx - 6), static_cast<int16_t>(cy - 1), 1, col);
            p.drawHLine(static_cast<int16_t>(cx + 6), static_cast<int16_t>(cy - 1), 1, col);
            return;
        case ModuleIcon::HexCode:
            p.drawLine(static_cast<int16_t>(cx - 5), cy, static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy - 3), col);
            p.drawLine(static_cast<int16_t>(cx - 5), cy, static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy + 3), col);
            p.drawLine(static_cast<int16_t>(cx + 5), cy, static_cast<int16_t>(cx + 2), static_cast<int16_t>(cy - 3), col);
            p.drawLine(static_cast<int16_t>(cx + 5), cy, static_cast<int16_t>(cx + 2), static_cast<int16_t>(cy + 3), col);
            p.drawLine(static_cast<int16_t>(cx + 1), static_cast<int16_t>(cy - 4),
                       static_cast<int16_t>(cx - 1), static_cast<int16_t>(cy + 4), col);
            return;
        case ModuleIcon::I2cBus:
            p.drawHLine(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy - 2), 11, col);
            p.drawHLine(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy + 2), 11, col);
            p.fillCircle(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy - 2), 1, col);
            p.fillCircle(static_cast<int16_t>(cx + 2), static_cast<int16_t>(cy + 2), 1, col);
            return;
        case ModuleIcon::Keycap:
            p.drawRoundRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy - 5), 11, 10, 2, col);
            p.fillRect(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy - 1), 5, 2, col);
            return;
        case ModuleIcon::RfAntenna:
            p.drawVLine(cx, static_cast<int16_t>(cy - 3), 8, col);
            p.fillCircle(cx, static_cast<int16_t>(cy - 3), 1, col);
            p.drawArc(cx, static_cast<int16_t>(cy - 3), 4, 3, 315.0f, 45.0f, col);
            p.drawArc(cx, static_cast<int16_t>(cy - 3), 4, 3, 135.0f, 225.0f, col);
            p.drawHLine(static_cast<int16_t>(cx - 3), static_cast<int16_t>(cy + 5), 7, col);
            return;
        case ModuleIcon::NfcCard:
            p.drawRoundRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy - 4), 7, 9, 1, col);
            p.drawArc(static_cast<int16_t>(cx + 1), cy, 4, 3, 310.0f, 50.0f, col);
            p.drawArc(static_cast<int16_t>(cx + 1), cy, 6, 5, 315.0f, 45.0f, col);
            return;
        case ModuleIcon::IrRx:
            p.drawArc(static_cast<int16_t>(cx + 2), cy, 4, 3, 90.0f, 270.0f, col);
            p.drawVLine(static_cast<int16_t>(cx + 2), static_cast<int16_t>(cy - 4), 9, col);
            p.drawHLine(static_cast<int16_t>(cx - 5), cy, 4, col);
            p.drawPixel(static_cast<int16_t>(cx - 3), static_cast<int16_t>(cy - 2), col);
            p.drawPixel(static_cast<int16_t>(cx - 3), static_cast<int16_t>(cy + 2), col);
            return;
        case ModuleIcon::GpsPin:
            p.drawCircle(cx, static_cast<int16_t>(cy - 2), 3, col);
            p.fillCircle(cx, static_cast<int16_t>(cy - 2), 1, col);
            p.drawLine(static_cast<int16_t>(cx - 3), cy, cx, static_cast<int16_t>(cy + 5), col);
            p.drawLine(static_cast<int16_t>(cx + 3), cy, cx, static_cast<int16_t>(cy + 5), col);
            return;
        case ModuleIcon::SdCard:
            p.drawVLine(static_cast<int16_t>(cx - 4), static_cast<int16_t>(cy - 5), 11, col);
            p.drawHLine(static_cast<int16_t>(cx - 4), static_cast<int16_t>(cy - 5), 6, col);
            p.drawLine(static_cast<int16_t>(cx + 2), static_cast<int16_t>(cy - 5),
                       static_cast<int16_t>(cx + 4), static_cast<int16_t>(cy - 3), col);
            p.drawVLine(static_cast<int16_t>(cx + 4), static_cast<int16_t>(cy - 3), 9, col);
            p.drawHLine(static_cast<int16_t>(cx - 4), static_cast<int16_t>(cy + 5), 9, col);
            p.drawVLine(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy - 3), 3, col);
            p.drawVLine(cx, static_cast<int16_t>(cy - 3), 3, col);
            return;
        case ModuleIcon::QrCode:
            // Three finder squares + data dots
            p.drawRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy - 5), 4, 4, col);
            p.drawRect(static_cast<int16_t>(cx + 1), static_cast<int16_t>(cy - 5), 4, 4, col);
            p.drawRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy + 1), 4, 4, col);
            p.fillRect(static_cast<int16_t>(cx + 1), static_cast<int16_t>(cy + 1), 2, 2, col);
            p.fillRect(static_cast<int16_t>(cx + 3), static_cast<int16_t>(cy + 3), 2, 2, col);
            p.drawPixel(static_cast<int16_t>(cx + 4), static_cast<int16_t>(cy + 1), col);
            p.drawPixel(static_cast<int16_t>(cx + 1), static_cast<int16_t>(cy + 4), col);
            return;
        case ModuleIcon::Mic:
            // Studio capsule + U-cradle + stand
            p.fillRoundRect(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy - 5), 5, 7, 2, col);
            p.drawArc(cx, static_cast<int16_t>(cy), 4, 3, 0.0f, 180.0f, col);
            p.drawVLine(cx, static_cast<int16_t>(cy + 4), 2, col);
            p.drawHLine(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy + 5), 5, col);
            return;
        case ModuleIcon::Script:
            // Terminal / DuckyScript prompt (>_)
            p.drawRoundRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy - 5), 11, 10, 2, col);
            p.drawLine(static_cast<int16_t>(cx - 3), static_cast<int16_t>(cy - 2),
                       static_cast<int16_t>(cx - 1), cy, col);
            p.drawLine(static_cast<int16_t>(cx - 3), static_cast<int16_t>(cy + 2),
                       static_cast<int16_t>(cx - 1), cy, col);
            p.drawHLine(static_cast<int16_t>(cx + 1), static_cast<int16_t>(cy + 2), 3, col);
            return;
        case ModuleIcon::Portal:
            // Globe / Captive Web Portal
            p.drawCircle(cx, cy, 5, col);
            p.drawHLine(static_cast<int16_t>(cx - 5), cy, 11, col);
            p.drawVLine(cx, static_cast<int16_t>(cy - 5), 11, col);
            p.drawArc(cx, cy, 3, 2, 0.0f, 360.0f, col);
            return;
        case ModuleIcon::Generic:
        default:
            p.fillCircle(cx, cy, 2, col);
            return;
    }
}

void drawDeviceKindIcon(BandPainter& p, DeviceKind kind, int16_t cx, int16_t cy, uint16_t col) {
    if (!p.intersects(static_cast<int16_t>(cy - 6), 13)) return;
    switch (kind) {
        case DeviceKind::Phone:
            p.drawRoundRect(static_cast<int16_t>(cx - 3), static_cast<int16_t>(cy - 5), 7, 11, 1, col);
            p.drawHLine(static_cast<int16_t>(cx - 1), static_cast<int16_t>(cy + 3), 3, col);
            break;
        case DeviceKind::Tablet:
            p.drawRoundRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy - 4), 10, 8, 1, col);
            p.drawPixel(static_cast<int16_t>(cx + 3), cy, col);
            break;
        case DeviceKind::Laptop:
            p.drawRect(static_cast<int16_t>(cx - 4), static_cast<int16_t>(cy - 4), 9, 6, col);
            p.drawHLine(static_cast<int16_t>(cx - 6), static_cast<int16_t>(cy + 3), 13, col);
            break;
        case DeviceKind::Audio:
            p.drawArc(cx, cy, 4, 3, 180.0f, 360.0f, col);
            p.fillRect(static_cast<int16_t>(cx - 5), cy, 2, 4, col);
            p.fillRect(static_cast<int16_t>(cx + 4), cy, 2, 4, col);
            break;
        case DeviceKind::Watch:
            p.drawRoundRect(static_cast<int16_t>(cx - 3), static_cast<int16_t>(cy - 3), 7, 7, 2, col);
            p.drawHLine(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy - 5), 5, col);
            p.drawHLine(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy + 5), 5, col);
            break;
        case DeviceKind::Tracker:
            p.drawCircle(cx, cy, 4, col);
            p.fillCircle(cx, cy, 1, col);
            break;
        case DeviceKind::Tv:
            p.drawRoundRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy - 4), 11, 7, 1, col);
            p.drawHLine(static_cast<int16_t>(cx - 3), static_cast<int16_t>(cy + 4), 7, col);
            break;
        case DeviceKind::Printer:
            p.drawRect(static_cast<int16_t>(cx - 3), static_cast<int16_t>(cy - 5), 7, 3, col);
            p.drawRoundRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy - 2), 11, 5, 1, col);
            p.drawHLine(static_cast<int16_t>(cx - 3), static_cast<int16_t>(cy + 4), 7, col);
            break;
        case DeviceKind::Camera:
            p.drawRoundRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy - 3), 11, 7, 1, col);
            p.drawCircle(cx, static_cast<int16_t>(cy + 1), 2, col);
            break;
        case DeviceKind::Router:
            p.drawRoundRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy), 11, 4, 1, col);
            p.drawVLine(static_cast<int16_t>(cx - 3), static_cast<int16_t>(cy - 4), 4, col);
            p.drawVLine(static_cast<int16_t>(cx + 3), static_cast<int16_t>(cy - 4), 4, col);
            break;
        case DeviceKind::Console:
            p.drawRoundRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy - 3), 11, 6, 2, col);
            p.drawHLine(static_cast<int16_t>(cx - 3), cy, 3, col);
            p.drawVLine(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy - 1), 3, col);
            p.drawPixel(static_cast<int16_t>(cx + 2), static_cast<int16_t>(cy - 1), col);
            p.drawPixel(static_cast<int16_t>(cx + 3), static_cast<int16_t>(cy + 1), col);
            break;
        case DeviceKind::Nas:
            p.drawRoundRect(static_cast<int16_t>(cx - 4), static_cast<int16_t>(cy - 5), 9, 10, 1, col);
            p.drawHLine(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy - 2), 5, col);
            p.drawHLine(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy + 1), 5, col);
            break;
        case DeviceKind::IoT:
            p.drawCircle(cx, cy, 3, col);
            p.drawVLine(cx, static_cast<int16_t>(cy - 5), 2, col);
            p.drawVLine(cx, static_cast<int16_t>(cy + 4), 2, col);
            p.drawHLine(static_cast<int16_t>(cx - 5), cy, 2, col);
            p.drawHLine(static_cast<int16_t>(cx + 4), cy, 2, col);
            break;
        default:
            p.drawCircle(cx, cy, 3, col);
            break;
    }
}

void drawUsbPlugIcon(BandPainter& p, int16_t cx, int16_t cy, uint16_t color,
                     uint16_t detailColor, bool connected) {
    if (!p.intersects(static_cast<int16_t>(cy - 12), 25)) return;
    // Sleek vertical USB-C plug silhouette (top connector tip -> body -> cable)
    p.drawRoundRect(static_cast<int16_t>(cx - 5), static_cast<int16_t>(cy - 10), 11, 6, 2, color);
    p.fillRect(static_cast<int16_t>(cx - 2), static_cast<int16_t>(cy - 8), 2, 2, detailColor);
    p.fillRect(static_cast<int16_t>(cx + 1), static_cast<int16_t>(cy - 8), 2, 2, detailColor);
    // Plug grip housing
    p.fillRoundRect(static_cast<int16_t>(cx - 7), static_cast<int16_t>(cy - 4), 15, 10, 3, color);
    p.fillRect(static_cast<int16_t>(cx - 3), static_cast<int16_t>(cy), 7, 2, detailColor);
    // Strain relief + cable stem
    p.fillRect(static_cast<int16_t>(cx - 3), static_cast<int16_t>(cy + 6), 7, 3, color);
    p.fillRect(static_cast<int16_t>(cx - 1), static_cast<int16_t>(cy + 9), 3, 4, color);
    if (connected) {
        p.fillCircle(static_cast<int16_t>(cx + 9), static_cast<int16_t>(cy - 7), 3, detailColor);
    }
}

void drawBleWavesIcon(BandPainter& p, int16_t cx, int16_t cy, uint16_t color,
                      uint16_t waveColor) {
    if (!p.intersects(static_cast<int16_t>(cy - 12), 25)) return;
    drawCategoryIcon(p, Category::Ble, cx, cy, color, 1);
    p.drawArc(cx, cy, 10, 9, 322.0f, 38.0f, waveColor);
    p.drawArc(cx, cy, 10, 9, 142.0f, 218.0f, waveColor);
    p.drawArc(cx, cy, 14, 13, 328.0f, 32.0f, waveColor);
    p.drawArc(cx, cy, 14, 13, 148.0f, 212.0f, waveColor);
}

// A rooftop listening station. Scenery is decorative, never a count of results.
static void drawListeningScene(BandPainter& p, const Theme& t, bool ble, uint8_t phase) {
    if (!p.intersects(23, 55)) return;
    const unsigned f = phase % 12;
    constexpr int pan[] = {-3,-3,-2,-1,0,2,3,3,2,1,0,-2};
    const int look = pan[f];
    const uint16_t sky = t.surfaceHi;
    const uint16_t light = t.accentBright;
    // Staggered skyline with a few lit windows.
    constexpr int heights[] = {17,26,12,22,32,14,20,11};
    for (int i = 0; i < 16; ++i) {
        const int x = 10 + i * 14;
        const int y = 75 - heights[i % 8];
        if (!p.intersects(y, 76 - y)) continue;
        p.fillRect(x, y, 12, 75 - y, sky);
        for (int col = 0; col < 2; ++col) {
            for (int row = 0; y + 5 + row * 5 < 75; ++row) {
                const int k = i * 7 + row * 3 + col;
                if (k % 3 == 1) continue;
                p.fillRect(x + 2 + col * 5, y + 3 + row * 5, 3, 2,
                           k % 17 == 0 ? light : t.surface);
            }
        }
    }
    p.drawHLine(10, 75, 220, t.divider);
    for (int j = 0; j < 5; ++j) {
        const int x = 23 + j * 48;
        const int y = 27 + (j * 7) % 13;
        if ((f + 3 * j) % 12 < 2) {
            p.drawHLine(x - 2, y, 5, light);
            p.drawVLine(x, y - 2, 5, light);
        } else p.drawPixel(x, y, t.textDim);
    }

    // Byte leans into the headphones and follows the expanding wavefront.
    const int cx = 120 + look;
    const int cy = 57 + (f == 0 || f == 6 ? 1 : 0);
    p.fillRoundRect(86, 69, 68, 7, 3, t.bg);
    p.fillRect(cx - 16, cy - 9, 32, 18, t.accent);
    p.fillRect(cx - 12, cy - 12, 24, 24, t.accent);
    p.fillRect(cx - 11, cy + 12, 7, 3, light);
    p.fillRect(cx + 4, cy + 12, 7, 3, light);
    p.fillRect(cx - 12, cy - 16, 24, 3, t.textPrimary);
    for (int side : {-1, 1}) {
        const int edge = cx + side * 16;
        p.fillRect(cx + side * 13 - 2, cy - 14, 4, 4, t.textPrimary);
        p.fillRect(edge - 2, cy - 11, 4, 6, t.textPrimary);
        p.fillRect(edge - 3, cy - 6, 6, 13, t.bg);
        p.fillRect(cx + side * 19 - 2, cy - 4, 4, 9, light);
        const int ex = cx + side * 6 + look / 2;
        p.fillRect(ex - 2, cy - (f == 8 ? 0 : 4), 4, f == 8 ? 2 : 6, t.onAccent);
        const int hand = cx + 25 * side;
        const int hy = cy + 5 + (side == 1 ? look : -look);
        p.fillRect(hand - 4, hy, 8, 4, t.accent);
        p.fillRect(hand - 4, hy - 4, 2, 4, t.accent);
        p.fillRect(hand + 2, hy - 4, 2, 4, t.accent);
        for (int wave = 0; wave < 2; ++wave) {
            const unsigned age = (f + 6 * wave) % 12;
            const int r = 28 + age * 3;
            const uint16_t ink = age < 4 ? t.accentBright : age < 8 ? t.accent : t.textDim;
            p.drawArc(cx, cy - 3, r, r - 1, side < 0 ? 160 : 340, side < 0 ? 200 : 20, ink);
        }
    }
    p.fillRect(cx - 3, cy + 5, 6, 2, t.onAccent);
    p.fillRect(cx + 3, cy + 3, 2, 2, t.onAccent);
    drawCategoryIcon(p, ble ? Category::Ble : Category::WiFi, cx + look, 31, light);
}

void drawConnectScene(BandPainter& p, const Theme& t, ConnectScene kind,
                      const char* title, const char* subtitle,
                      const char* pillLabel, uint8_t phase) {
    const int16_t midX = Layout::kW / 2;
    if (!p.intersects(Layout::kPanel.y, Layout::kPanel.h)) return;
    p.fillRoundRect(Layout::kPanel, Layout::kRadius, t.surface);
    const int f = phase % 12;
    constexpr int bob[] = {0, 0, -1, -2, -2, -1, 0, 0, 1, 1, 1, 0};
    if (kind == ConnectScene::WifiScan || kind == ConnectScene::BleScan) {
        drawListeningScene(p, t, kind == ConnectScene::BleScan, phase);
    } else if (p.intersects(23, 52)) {
        // Waiting scenes never draw a success check before the transport is ready.
        p.drawHLine(34, 69, 172, t.surfaceHi);
        p.fillRoundRect(54, 68, 46, 3, 1, t.divider);
        p.fillRoundRect(152, 68, 40, 3, 1, t.divider);
        if (kind == ConnectScene::UsbWait) {
            constexpr int push[] = {0, 1, 3, 6, 10, 13, 15, 15, 13, 9, 4, 1};
            const int dx = push[f];
            const int plug = 99 + dx;
            drawByteMini(p, t, 70 + dx, 55 + bob[f], ByteMood::Curious, f);
            p.fillRect(85 + dx, 53, 16, 4, t.accentBright);
            p.fillRoundRect(plug, 48, 21, 14, 3, t.accent);
            p.fillRoundRect(plug + 20, 51, 10, 8, 2, t.textPrimary);
            p.fillRect(plug + 26, 53, 3, 4, t.textDim);
            for (int i = 0; i < 3; ++i) p.drawVLine(plug + 5 + i * 4, 52, 6, t.onAccent);
            p.fillRoundRect(152, 33, 37, 35, 4, t.surfaceHi);
            p.fillRoundRect(157, 38, 27, 16, 2, t.bg);
            p.drawTextMidCentered("PC", 170, 46, t.accentBright, FontRole::Mono);
            p.fillRect(152, 51, 4, 8, t.bg);
            p.fillRect(160, 60, 12, 2, t.textDim);
            p.fillRect(180, 59, 3, 3, f < 6 ? t.warn : t.textDim);
            if (dx > 10) {
                p.drawLine(146, 47, 143, 43, t.warn);
                p.drawLine(146, 63, 143, 67, t.warn);
            }
        } else if (kind == ConnectScene::BlePair) {
            drawByteMini(p, t, 75, 55 + bob[f], ByteMood::Alert, f);
            p.fillRoundRect(153, 32, 38, 28, 4, t.textSecondary);
            p.fillRoundRect(156, 35, 32, 22, 2, t.bg);
            p.fillRect(169, 60, 6, 5, t.textSecondary);
            p.fillRect(162, 65, 20, 3, t.textSecondary);
            drawCategoryIcon(p, Category::Ble, 172, 46, t.accentBright);
            for (int i = 0; i < 3; ++i) {
                const int age = (f + 4 * i) % 12;
                const int r = 9 + age * 4;
                p.drawArc(93, 49, r, r - 2, 337, 23,
                          age < 4 ? t.accentBright : age < 8 ? t.accent : t.textDim);
            }
        } else {
            drawByteMini(p, t, 75, 55 + bob[f], ByteMood::Alert, f);
            // Paper plane arcs over to the router.
            const int x = 89 + f * 6;
            const int y = 48 - f * (11 - f) / 2;
            p.drawHLine(x - 15, y - 2, 6, t.textDim);
            p.drawHLine(x - 12, y + 2, 4, t.accentBright);
            p.fillTriangle(x - 7, y - 5, x + 8, y, x - 5, y + 5, t.textPrimary);
            p.drawLine(x - 5, y + 1, x + 6, y, t.accent);
            p.fillRoundRect(154, 56, 38, 12, 3, t.surfaceHi);
            p.fillRect(157, 42, 3, 15, t.textSecondary);
            p.fillRect(186, 42, 3, 15, t.textSecondary);
            drawCategoryIcon(p, Category::WiFi, 173, 43, t.accentBright);
            for (int i = 0; i < 3; ++i)
                p.fillRect(160 + i * 6, 61, 3, 3, f % 3 == i ? t.accentBright : t.textDim);
        }
    }

    // Crisp title, optional highlighted pill (e.g. "Krax-Remote"), and subtitle
    const int16_t titleY = static_cast<int16_t>(Layout::kContentY + 67);
    if (title && title[0]) {
        const int16_t tw = p.textWidth(title, FontRole::Title);
        if (tw <= Layout::kW - 24) {
            p.drawTextMidCentered(title, midX, titleY, t.textPrimary, FontRole::Title);
        } else {
            p.drawTextEllipsized(title, 12, titleY, Layout::kW - 24, t.textPrimary, FontRole::Title);
        }
    }

    const int16_t subY = static_cast<int16_t>(Layout::kContentY + 86);
    if (pillLabel && pillLabel[0] && p.textWidth(pillLabel, FontRole::Mono) > Layout::kPanel.w - 24) {
        p.drawTextEllipsized(pillLabel, 18, subY, Layout::kPanel.w - 24, t.accentBright, FontRole::Mono);
    } else if (pillLabel && pillLabel[0]) {
        const int16_t pw = static_cast<int16_t>(p.textWidth(pillLabel, FontRole::Mono) + 12);
        const int16_t px = static_cast<int16_t>(midX - pw / 2);
        p.fillRoundRect(px, static_cast<int16_t>(subY - 7), pw, 14, 4, t.accentSoft);
        p.drawTextMidCentered(pillLabel, midX, subY, t.accentBright, FontRole::Mono);
    } else if (subtitle && subtitle[0]) {
        const int16_t sw = p.textWidth(subtitle, FontRole::Micro);
        if (sw < Layout::kW - 24) {
            p.drawTextMidCentered(subtitle, midX, subY, t.textSecondary, FontRole::Micro);
        } else {
            p.drawTextEllipsized(subtitle, 12, subY, Layout::kW - 24, t.textSecondary, FontRole::Micro);
        }
    }
}

void drawStagePipeline(BandPainter& p, const Theme& t, int16_t y, uint8_t activeStage, bool done) {
    if (!p.intersects(static_cast<int16_t>(y - 7), 15)) return;
    static constexpr const char* kLabels[4] = {"ARP", "mDNS", "SSDP", "PORT"};
    const int16_t stepW = 54;
    const int16_t startX = 12;
    for (uint8_t i = 0; i < 4; ++i) {
        const int16_t x = static_cast<int16_t>(startX + i * stepW);
        const bool isDone = done || i < activeStage;
        const bool isCur  = !done && i == activeStage;
        const uint16_t bg = isCur ? t.accent : (isDone ? t.accentSoft : t.surface);
        const uint16_t fg = isCur ? t.onAccent : (isDone ? t.ok : t.textDim);
        p.fillRoundRect(x, static_cast<int16_t>(y - 6), 46, 12, 3, bg);
        p.drawTextMidCentered(kLabels[i], static_cast<int16_t>(x + 23), y, fg, FontRole::Micro);
        if (i < 3) {
            p.drawHLine(static_cast<int16_t>(x + 47), y, 6, isDone ? t.ok : t.divider);
        }
    }
}

} // namespace krax::ui
