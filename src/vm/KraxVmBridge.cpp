#include "KraxVm.hpp"
#include "BoardConfig.hpp"
#include "core/IrModel.hpp"
#include "core/LittleFsMount.hpp"
#include "core/Logger.hpp"
#include "hal/BoardPins.hpp"
#include "services/ServiceHub.hpp"
#include "ui/Theme.hpp"
#include <Arduino.h>
#include <LittleFS.h>
#include <NimBLEDevice.h>
#include <WiFi.h>
#include <Wire.h>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <driver/i2s.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <new>

namespace krax::vm {

namespace {

constexpr i2s_port_t kMicI2sPort = I2S_NUM_0;
constexpr uint32_t   kMicSampleRate = 16000;
constexpr size_t     kKvMaxFileBytes = 2048;

ui::FontRole parseFontRole(const KraxVm& vm, const Value& v) {
    if (v.type == Value::StrRef) {
        const char* s = vm.resolveStr(v);
        if (strcasecmp(s, "micro") == 0 || strcasecmp(s, "xs") == 0)     return ui::FontRole::Micro;
        if (strcasecmp(s, "sm") == 0 || strcasecmp(s, "body") == 0)      return ui::FontRole::Body;
        if (strcasecmp(s, "md") == 0 || strcasecmp(s, "title") == 0)     return ui::FontRole::Title;
        if (strcasecmp(s, "mono") == 0)                                   return ui::FontRole::Mono;
        if (strcasecmp(s, "lg") == 0 || strcasecmp(s, "heading") == 0)   return ui::FontRole::Heading;
        if (strcasecmp(s, "xl") == 0 || strcasecmp(s, "hero") == 0)      return ui::FontRole::Hero;
        return ui::FontRole::Body;
    }
    const int32_t idx = KraxVm::asInt(v);
    if (idx < 0 || idx > 5) return ui::FontRole::Body;
    return static_cast<ui::FontRole>(idx);
}

bool looksLikeFontRoleToken(const KraxVm&, const Value&) = delete;

size_t utf8ByteOffset(const char* s, int32_t codepointIdx) {
    if (!s || codepointIdx <= 0) return 0;
    size_t pos = 0;
    int32_t cp = 0;
    while (s[pos] != '\0' && cp < codepointIdx) {
        const uint8_t b = static_cast<uint8_t>(s[pos]);
        if ((b & 0x80u) == 0) pos += 1;
        else if ((b & 0xE0u) == 0xC0u) pos += (s[pos + 1] ? 2 : 1);
        else if ((b & 0xF0u) == 0xE0u) pos += (s[pos + 1] && s[pos + 2] ? 3 : 1);
        else if ((b & 0xF8u) == 0xF0u) pos += (s[pos + 1] && s[pos + 2] && s[pos + 3] ? 4 : 1);
        else pos += 1;
        ++cp;
    }
    return pos;
}

uint8_t parseAlign(const KraxVm& vm, const Value& v) {
    if (v.type == Value::StrRef) {
        const char* s = vm.resolveStr(v);
        if (strcasecmp(s, "center") == 0) return 1;
        if (strcasecmp(s, "right") == 0)  return 2;
        return 0;
    }
    const int32_t idx = KraxVm::asInt(v);
    return (idx == 1 || idx == 2) ? static_cast<uint8_t>(idx) : 0;
}

ToastTone parseTone(const KraxVm& vm, const Value& v) {
    if (v.type == Value::StrRef) {
        const char* s = vm.resolveStr(v);
        if (strcasecmp(s, "ok") == 0)   return ToastTone::Ok;
        if (strcasecmp(s, "warn") == 0) return ToastTone::Warn;
        if (strcasecmp(s, "err") == 0)  return ToastTone::Err;
        return ToastTone::Info;
    }
    const int32_t idx = KraxVm::asInt(v);
    if (idx == 1) return ToastTone::Ok;
    if (idx == 2) return ToastTone::Warn;
    if (idx == 3) return ToastTone::Err;
    return ToastTone::Info;
}

uint16_t themeColorByToken(const ui::UiHost& host, const KraxVm& vm, const Value& v) {
    const auto& t = host.theme();
    if (v.type == Value::StrRef) {
        const char* s = vm.resolveStr(v);
        if (strcasecmp(s, "bg") == 0)            return t.bg;
        if (strcasecmp(s, "surface") == 0)       return t.surface;
        if (strcasecmp(s, "surfaceAlt") == 0)    return t.surfaceAlt;
        if (strcasecmp(s, "surfaceHi") == 0)     return t.surfaceHi;
        if (strcasecmp(s, "divider") == 0)       return t.divider;
        if (strcasecmp(s, "textPrimary") == 0 || strcasecmp(s, "text") == 0) return t.textPrimary;
        if (strcasecmp(s, "textSecondary") == 0) return t.textSecondary;
        if (strcasecmp(s, "textDim") == 0 || strcasecmp(s, "dim") == 0)      return t.textDim;
        if (strcasecmp(s, "accent") == 0)        return t.accent;
        if (strcasecmp(s, "accentBright") == 0)  return t.accentBright;
        if (strcasecmp(s, "accentSoft") == 0)    return t.accentSoft;
        if (strcasecmp(s, "onAccent") == 0)      return t.onAccent;
        if (strcasecmp(s, "ok") == 0)            return t.ok;
        if (strcasecmp(s, "warn") == 0)          return t.warn;
        if (strcasecmp(s, "danger") == 0)        return t.danger;
        return t.accentBright;
    }
    switch (KraxVm::asInt(v)) {
        case 0:  return t.bg;
        case 1:  return t.surface;
        case 2:  return t.surfaceAlt;
        case 3:  return t.surfaceHi;
        case 4:  return t.divider;
        case 5:  return t.textPrimary;
        case 6:  return t.textSecondary;
        case 7:  return t.textDim;
        case 8:  return t.accent;
        case 9:  return t.accentBright;
        case 10: return t.accentSoft;
        case 11: return t.onAccent;
        case 12: return t.ok;
        case 13: return t.warn;
        case 14: return t.danger;
        default: return host.services().config.themeIndex;
    }
}

uint16_t resolveColor565(const ui::UiHost& host, const KraxVm& vm, const Value& v) {
    if (v.type == Value::StrRef) {
        const char* s = vm.resolveStr(v);
        if (s[0] == '#') {
            char* endp = nullptr;
            const unsigned long hex = strtoul(s + 1, &endp, 16);
            if (endp != s + 1) {
                return ui::rgb565(static_cast<uint8_t>((hex >> 16) & 0xFFu),
                                  static_cast<uint8_t>((hex >> 8) & 0xFFu),
                                  static_cast<uint8_t>(hex & 0xFFu));
            }
        }
        return themeColorByToken(host, vm, v);
    }
    const int32_t c = KraxVm::asInt(v);
    if (c > 0xFFFF) {
        return ui::rgb565(static_cast<uint8_t>((c >> 16) & 0xFF),
                          static_cast<uint8_t>((c >> 8) & 0xFF),
                          static_cast<uint8_t>(c & 0xFF));
    }
    return static_cast<uint16_t>(c);
}

const char* actionKindToStr(uint8_t kind) {
    switch (static_cast<ui::ActionKind>(kind)) {
        case ui::ActionKind::Up:       return "up";
        case ui::ActionKind::Down:     return "down";
        case ui::ActionKind::Left:     return "left";
        case ui::ActionKind::Right:    return "right";
        case ui::ActionKind::Select:   return "select";
        case ui::ActionKind::Back:     return "back";
        case ui::ActionKind::Action:   return "action";
        case ui::ActionKind::Shortcut: return "shortcut";
        case ui::ActionKind::Delete:   return "delete";
        case ui::ActionKind::Char:     return "char";
        default:                       return "none";
    }
}

void hsvToRgb(float hDeg, float sNorm, float vNorm, uint8_t& r, uint8_t& g, uint8_t& b) {
    float h = fmodf(hDeg, 360.0f);
    if (h < 0.0f) h += 360.0f;
    if (sNorm < 0.0f) sNorm = 0.0f;
    if (sNorm > 1.0f) sNorm = 1.0f;
    if (vNorm < 0.0f) vNorm = 0.0f;
    if (vNorm > 1.0f) vNorm = 1.0f;

    const float c = vNorm * sNorm;
    const float x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f));
    const float m = vNorm - c;

    float rf = 0, gf = 0, bf = 0;
    if (h < 60.0f)       { rf = c; gf = x; }
    else if (h < 120.0f) { rf = x; gf = c; }
    else if (h < 180.0f) { gf = c; bf = x; }
    else if (h < 240.0f) { gf = x; bf = c; }
    else if (h < 300.0f) { rf = x; bf = c; }
    else                 { rf = c; bf = x; }

    r = static_cast<uint8_t>((rf + m) * 255.0f + 0.5f);
    g = static_cast<uint8_t>((gf + m) * 255.0f + 0.5f);
    b = static_cast<uint8_t>((bf + m) * 255.0f + 0.5f);
}

bool initEs8311Mic(I2cBus& bus) {
    auto wr = [&](uint8_t reg, uint8_t val) {
        return bus.writeReg8(I2cAddr::kEs8311, reg, val) == Error::None;
    };
    if (!wr(0x00, 0x1F)) return false;
    delay(10);
    bool ok = true;
    ok &= wr(0x00, 0x00);
    ok &= wr(0x00, 0x80);
    ok &= wr(0x01, 0xBF);
    ok &= wr(0x02, 0x18);
    ok &= wr(0x03, 0x10);
    ok &= wr(0x04, 0x10);
    ok &= wr(0x05, 0x00);
    ok &= wr(0x06, 0x03);
    ok &= wr(0x07, 0x00);
    ok &= wr(0x08, 0xFF);
    ok &= wr(0x09, 0x0C);
    ok &= wr(0x0A, 0x0C);
    ok &= wr(0x0D, 0x01);
    ok &= wr(0x0E, 0x02);
    ok &= wr(0x12, 0x02);
    ok &= wr(0x13, 0x00);
    ok &= wr(0x14, 0x1A);
    ok &= wr(0x15, 0x40);
    ok &= wr(0x16, 0x04);
    ok &= wr(0x17, 0xBF);
    ok &= wr(0x1C, 0x6A);
    ok &= wr(0x32, 0x00);
    ok &= wr(0x37, 0x08);
    ok &= wr(0x44, 0x08);
    return ok;
}

void shutdownEs8311Mic(I2cBus& bus) {
    bus.writeReg8(I2cAddr::kEs8311, 0x32, 0x00);
    bus.writeReg8(I2cAddr::kEs8311, 0x14, 0x00);
    bus.writeReg8(I2cAddr::kEs8311, 0x0E, 0xFF);
    bus.writeReg8(I2cAddr::kEs8311, 0x0D, 0xFC);
    bus.writeReg8(I2cAddr::kEs8311, 0x00, 0x00);
}

bool startMicRx(I2cBus& bus) {
    i2s_config_t cfg{};
    cfg.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_RX);
    cfg.sample_rate = kMicSampleRate;
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
    cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    cfg.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
    cfg.dma_buf_count = 4;
    cfg.dma_buf_len = 128;
    cfg.use_apll = false;

    if (i2s_driver_install(kMicI2sPort, &cfg, 0, nullptr) != ESP_OK) return false;

    i2s_pin_config_t pins{};
    pins.mck_io_num = I2S_PIN_NO_CHANGE;
    pins.bck_io_num = BoardPins::kI2sBclk;
    pins.ws_io_num = BoardPins::kI2sLrck;
    pins.data_out_num = I2S_PIN_NO_CHANGE;
    pins.data_in_num = BoardPins::kI2sDin;

    if (i2s_set_pin(kMicI2sPort, &pins) != ESP_OK) {
        i2s_driver_uninstall(kMicI2sPort);
        return false;
    }
    i2s_zero_dma_buffer(kMicI2sPort);
    delay(5);
    if (!initEs8311Mic(bus)) {
        i2s_driver_uninstall(kMicI2sPort);
        return false;
    }
    return true;
}

void stopMicRx(I2cBus& bus, bool& active) {
    if (!active) return;
    shutdownEs8311Mic(bus);
    i2s_driver_uninstall(kMicI2sPort);
    active = false;
}

bool ensureImuSample(KraxVm::BridgeHw& hw, I2cBus& bus, uint32_t nowMs) {
    if (!hw.imuAttempted) {
        hw.imuAttempted = true;
        hw.imu.begin(bus);
    }
    if (!hw.imu.isReady()) return false;
    if (hw.lastImuMs == 0 || (nowMs - hw.lastImuMs) >= 8u) {
        if (hw.imu.read(hw.imuSample)) {
            hw.lastImuMs = nowMs;
        }
    }
    return true;
}

void sanitizeKvToken(const char* src, char* dst, size_t maxLen, bool isKey) {
    if (!dst || maxLen == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && j + 1 < maxLen; ++i) {
        char c = src[i];
        if (c == '\r' || c == '\n') c = ' ';
        if (isKey && c == '=') c = '_';
        dst[j++] = c;
    }
    dst[j] = '\0';
}

bool readLineFromFile(File& f, char* out, size_t maxLen) {
    if (!f.available()) return false;
    size_t pos = 0;
    while (f.available()) {
        const int c = f.read();
        if (c < 0 || c == '\n') break;
        if (c == '\r') continue;
        if (pos + 1 < maxLen) out[pos++] = static_cast<char>(c);
    }
    out[pos] = '\0';
    return true;
}

bool kvGet(const char* slug, const char* key, char* outVal, size_t outSize) {
    if (!slug || !slug[0] || !key || !key[0] || !outVal || outSize == 0) return false;
    if (!ensureLittleFsMounted(true)) return false;

    char path[64]{};
    snprintf(path, sizeof(path), "/addons/%.40s.kv", slug);
    File f = LittleFS.open(path, FILE_READ);
    if (!f) return false;

    char cleanKey[48]{};
    sanitizeKvToken(key, cleanKey, sizeof(cleanKey), true);
    const size_t klen = strlen(cleanKey);

    char line[160]{};
    bool found = false;
    while (readLineFromFile(f, line, sizeof(line))) {
        if (strncmp(line, cleanKey, klen) == 0 && line[klen] == '=') {
            snprintf(outVal, outSize, "%s", line + klen + 1);
            found = true;
            break;
        }
    }
    f.close();
    return found;
}

bool kvSet(const char* slug, const char* key, const char* val, bool removeKey) {
    if (!slug || !slug[0] || !key || !key[0]) return false;
    if (!ensureLittleFsMounted(true)) return false;
    if (!LittleFS.exists("/addons")) LittleFS.mkdir("/addons");

    char path[64]{};
    char tmpPath[72]{};
    snprintf(path, sizeof(path), "/addons/%.40s.kv", slug);
    snprintf(tmpPath, sizeof(tmpPath), "/addons/%.40s.kv.tmp", slug);

    char cleanKey[48]{};
    char cleanVal[96]{};
    sanitizeKvToken(key, cleanKey, sizeof(cleanKey), true);
    sanitizeKvToken(val, cleanVal, sizeof(cleanVal), false);
    if (!cleanKey[0]) return false;
    const size_t klen = strlen(cleanKey);

    File dst = LittleFS.open(tmpPath, FILE_WRITE);
    if (!dst) return false;

    size_t writtenBytes = 0;
    uint16_t entryCount = 0;
    if (LittleFS.exists(path)) {
        File src = LittleFS.open(path, FILE_READ);
        if (src) {
            char line[160]{};
            while (readLineFromFile(src, line, sizeof(line))) {
                if (!line[0]) continue;
                if (strncmp(line, cleanKey, klen) == 0 && line[klen] == '=') continue;
                const size_t llen = strlen(line);
                if (entryCount >= 64 || writtenBytes + llen + 1u > kKvMaxFileBytes) break;
                dst.print(line);
                dst.print('\n');
                writtenBytes += llen + 1u;
                ++entryCount;
            }
            src.close();
        }
    }

    if (!removeKey) {
        const size_t addLen = klen + 1u + strlen(cleanVal) + 1u;
        if (writtenBytes + addLen > kKvMaxFileBytes) {
            dst.close();
            LittleFS.remove(tmpPath);
            return false;
        }
        dst.print(cleanKey);
        dst.print('=');
        dst.print(cleanVal);
        dst.print('\n');
    }
    dst.close();

    if (LittleFS.exists(path)) LittleFS.remove(path);
    return LittleFS.rename(tmpPath, path);
}

bool isGrovePin(int32_t pin) {
    return pin == BoardPins::kGroveScl || pin == BoardPins::kGroveSda; // GPIO 1 or 2
}

bool ensureGroveI2c(KraxVm::BridgeHw& hw) {
    if (hw.groveBusReady) return true;
    hw.groveBusReady = hw.groveBus.begin(Wire1, BoardPins::kGroveSda, BoardPins::kGroveScl, 100000);
    return hw.groveBusReady;
}

void releaseBle(ui::UiHost& host, KraxVm::BridgeHw& hw) {
    if (hw.bleSpoofAcquired) {
        host.services().bleSpoof.stop();
        hw.bleSpoofAcquired = false;
    }
    if (hw.bleCustomActive) {
        if (auto* adv = NimBLEDevice::getAdvertising()) adv->stop();
        NimBLEDevice::deinit(true);
        hw.bleCustomActive = false;
    }
}

void stopWifiScanState(ui::UiHost& host, KraxVm::BridgeHw& hw) {
    if (!hw.wifiAcquired) return;
    if (WiFi.getMode() != WIFI_OFF) {
        esp_wifi_scan_stop();
        esp_wifi_clear_ap_list();
    }
    WiFi.scanDelete();
    host.services().net.suspendAutoConnect(false);
    if (!host.services().net.isOnlineMode()) {
        WiFi.disconnect(true, false);
        WiFi.mode(WIFI_OFF);
    }
    hw.wifiScanBusy = false;
    hw.wifiAcquired = false;
}

void collectWifiResults(KraxVm::BridgeHw& hw) {
    hw.wifiApCount = 0;
    wifi_ap_record_t* recs = nullptr;
    const uint16_t n = NetService::takeScanRecords(recs, true);
    for (uint16_t i = 0; i < n; ++i) {
        char ssid[33]{};
        memcpy(ssid, recs[i].ssid, 32);
        ssid[32] = '\0';
        const int8_t rssi = recs[i].rssi;

        if (hw.wifiApCount >= 16 && rssi <= hw.wifiAps[15].rssi) continue;
        uint8_t pos = hw.wifiApCount < 16 ? hw.wifiApCount++ : 15;
        while (pos > 0 && hw.wifiAps[pos - 1].rssi < rssi) {
            hw.wifiAps[pos] = hw.wifiAps[pos - 1];
            --pos;
        }
        snprintf(hw.wifiAps[pos].ssid, sizeof(hw.wifiAps[pos].ssid), "%s", ssid[0] ? ssid : "<hidden>");
        hw.wifiAps[pos].rssi = rssi;
    }
    delete[] recs;
}

bool ensureActiveHid(Hal& hal, KraxVm::BridgeHw& hw) {
    if (hal.hid.isBleConnected()) {
        hal.hid.setActiveTransport(HidTransport::Ble);
        hw.hidUsed = true;
        return true;
    }
    if (hal.hid.isUsbMounted()) {
        hal.hid.setActiveTransport(HidTransport::Usb);
        hw.hidUsed = true;
        return true;
    }
    return false;
}

uint8_t lookupNamedHidKey(const char* name, uint8_t& outAscii) {
    outAscii = 0;
    if (!name || !name[0]) return 0;
    if (name[1] == '\0') {
        outAscii = static_cast<uint8_t>(name[0]);
        return 0;
    }
    if (strcasecmp(name, "enter") == 0 || strcasecmp(name, "return") == 0) return HidUsage::Enter;
    if (strcasecmp(name, "esc") == 0 || strcasecmp(name, "escape") == 0)   return HidUsage::Esc;
    if (strcasecmp(name, "back") == 0 || strcasecmp(name, "backspace") == 0) return HidUsage::Back;
    if (strcasecmp(name, "tab") == 0)   return HidUsage::Tab;
    if (strcasecmp(name, "space") == 0) return HidUsage::Space;
    if (strcasecmp(name, "right") == 0) return 0x4Fu;
    if (strcasecmp(name, "left") == 0)  return 0x50u;
    if (strcasecmp(name, "down") == 0)  return 0x51u;
    if (strcasecmp(name, "up") == 0)    return 0x52u;
    if (strcasecmp(name, "del") == 0 || strcasecmp(name, "delete") == 0) return 0x4Cu;
    if ((name[0] == 'f' || name[0] == 'F') && name[1] >= '1' && name[1] <= '9') {
        int num = atoi(name + 1);
        if (num >= 1 && num <= 12) return static_cast<uint8_t>(0x3Au + (num - 1));
    }
    return 0;
}

} // namespace

void KraxVm::releaseAllHardware(ui::UiHost& host) {
    auto& hal = host.services().hal;

    if (hw_.ledAcquired) {
        neopixelWrite(BoardPins::kRgbLed, 0, 0, 0);
        host.applyBrightness(host.services().config.brightness);
        hw_.ledAcquired = false;
    }
    if (hw_.audioAcquired || hal.audio.ready()) {
        hal.audio.end();
        hw_.audioAcquired = false;
    }
    stopMicRx(hal.i2c, hw_.micActive);

    if (hw_.irTx.isReady()) {
        hw_.irTx.end();
    }
    if (hw_.imu.isReady()) {
        hw_.imu.end();
    }
    hw_.imuAttempted = false;
    hw_.lastImuMs = 0;

    if (hw_.groveBusReady) {
        hw_.groveBus.end();
        hw_.groveBusReady = false;
    }
    if (hw_.groveGpioMask != 0) {
        if (hw_.groveGpioMask & 0x01u) pinMode(BoardPins::kGroveScl, INPUT);
        if (hw_.groveGpioMask & 0x02u) pinMode(BoardPins::kGroveSda, INPUT);
        hw_.groveGpioMask = 0;
    }

    releaseBle(host, hw_);
    stopWifiScanState(host, hw_);

    if (hw_.hidUsed) {
        hal.hid.releaseAll();
        hw_.hidUsed = false;
    }
    keepAwake_ = false;
}

Value KraxVm::dispatchSyscall(ui::UiHost& host, uint16_t sysId, const Value* args, uint8_t argc) {
    auto& hal = host.services().hal;
    auto arg = [&](uint8_t idx) -> Value {
        return idx < argc ? args[idx] : Value::nil();
    };

    switch (sysId) {
        // ---------------------------------------------------------------------
        // GFX (0x0001..0x000D)
        // ---------------------------------------------------------------------
        case KbcSys::GfxClear: {
            dl_.clear();
            DrawCmd cmd{};
            cmd.op = DrawOp::Clear;
            if (argc >= 1 && args[0].type != Value::Nil) {
                cmd.flags = 0x01u;
                cmd.color = resolveColor565(host, *this, args[0]);
            }
            dl_.push(cmd);
            return Value::nil();
        }
        case KbcSys::GfxFillRect:
        case KbcSys::GfxDrawRect: {
            DrawCmd cmd{};
            cmd.op = (sysId == KbcSys::GfxFillRect) ? DrawOp::FillRect : DrawOp::DrawRect;
            cmd.x = static_cast<int16_t>(asInt(arg(0)));
            cmd.y = static_cast<int16_t>(asInt(arg(1)));
            cmd.w = static_cast<int16_t>(asInt(arg(2)));
            cmd.h = static_cast<int16_t>(asInt(arg(3)));
            cmd.color = resolveColor565(host, *this, arg(4));
            dl_.push(cmd);
            return Value::nil();
        }
        case KbcSys::GfxFillRound:
        case KbcSys::GfxDrawRound: {
            DrawCmd cmd{};
            cmd.op = (sysId == KbcSys::GfxFillRound) ? DrawOp::FillRound : DrawOp::DrawRound;
            cmd.x = static_cast<int16_t>(asInt(arg(0)));
            cmd.y = static_cast<int16_t>(asInt(arg(1)));
            cmd.w = static_cast<int16_t>(asInt(arg(2)));
            cmd.h = static_cast<int16_t>(asInt(arg(3)));
            cmd.p1 = static_cast<int16_t>(asInt(arg(4)));
            cmd.color = resolveColor565(host, *this, arg(5));
            dl_.push(cmd);
            return Value::nil();
        }
        case KbcSys::GfxFillCircle:
        case KbcSys::GfxDrawCircle: {
            DrawCmd cmd{};
            cmd.op = (sysId == KbcSys::GfxFillCircle) ? DrawOp::FillCircle : DrawOp::DrawCircle;
            cmd.x = static_cast<int16_t>(asInt(arg(0)));
            cmd.y = static_cast<int16_t>(asInt(arg(1)));
            cmd.w = static_cast<int16_t>(asInt(arg(2)));
            cmd.color = resolveColor565(host, *this, arg(3));
            dl_.push(cmd);
            return Value::nil();
        }
        case KbcSys::GfxLine: {
            DrawCmd cmd{};
            cmd.op = DrawOp::Line;
            cmd.x = static_cast<int16_t>(asInt(arg(0)));
            cmd.y = static_cast<int16_t>(asInt(arg(1)));
            cmd.w = static_cast<int16_t>(asInt(arg(2)));
            cmd.h = static_cast<int16_t>(asInt(arg(3)));
            cmd.color = resolveColor565(host, *this, arg(4));
            dl_.push(cmd);
            return Value::nil();
        }
        case KbcSys::GfxPixel: {
            DrawCmd cmd{};
            cmd.op = DrawOp::Pixel;
            cmd.x = static_cast<int16_t>(asInt(arg(0)));
            cmd.y = static_cast<int16_t>(asInt(arg(1)));
            cmd.color = resolveColor565(host, *this, arg(2));
            dl_.push(cmd);
            return Value::nil();
        }
        case KbcSys::GfxText: {
            char buf[96]{};
            valueToStr(arg(0), buf, sizeof(buf));
            const uint16_t off = dl_.internText(buf);
            if (off == 0xFFFFu) return Value::nil();
            DrawCmd cmd{};
            cmd.op = DrawOp::Text;
            cmd.textOff = off;
            cmd.x = static_cast<int16_t>(asInt(arg(1)));
            cmd.y = static_cast<int16_t>(asInt(arg(2)));
            // Canonical signature: gfx.text(str, x, y, size?, color?, align?)
            const Value roleVal = argc >= 4 ? arg(3) : Value::nil();
            const Value colVal  = argc >= 5 ? arg(4) : Value::nil();
            const bool hasColor = colVal.type != Value::Nil;
            cmd.color = hasColor ? resolveColor565(host, *this, colVal) : 0;
            const uint8_t role = static_cast<uint8_t>(roleVal.type != Value::Nil ? parseFontRole(*this, roleVal) : ui::FontRole::Body);
            const uint8_t align = argc >= 6 ? parseAlign(*this, arg(5)) : 0;
            cmd.flags = static_cast<uint8_t>((role & 0x07u) | ((align & 0x03u) << 4) | (hasColor ? 0u : 0x80u));
            dl_.push(cmd);
            return Value::nil();
        }
        case KbcSys::GfxBar: {
            DrawCmd cmd{};
            cmd.op = DrawOp::Bar;
            cmd.x = static_cast<int16_t>(asInt(arg(0)));
            cmd.y = static_cast<int16_t>(asInt(arg(1)));
            cmd.w = static_cast<int16_t>(asInt(arg(2)));
            cmd.h = static_cast<int16_t>(asInt(arg(3)));
            cmd.p1 = static_cast<int16_t>(asInt(arg(4)));
            const bool hasCol = argc >= 6 && arg(5).type != Value::Nil;
            const bool hasBg  = argc >= 7 && arg(6).type != Value::Nil;
            cmd.color = hasCol ? resolveColor565(host, *this, arg(5)) : 0;
            cmd.bgColor = hasBg ? resolveColor565(host, *this, arg(6)) : 0;
            cmd.flags = static_cast<uint8_t>((hasCol ? 0u : 0x80u) | (hasBg ? 0x40u : 0u));
            dl_.push(cmd);
            return Value::nil();
        }
        case KbcSys::GfxQr: {
            char payload[96]{};
            valueToStr(arg(0), payload, sizeof(payload));
            dl_.setQr(payload);
            DrawCmd cmd{};
            cmd.op = DrawOp::Qr;
            cmd.x = static_cast<int16_t>(argc >= 2 ? asInt(arg(1)) : 6);
            cmd.y = static_cast<int16_t>(argc >= 3 ? asInt(arg(2)) : 5);
            cmd.w = static_cast<int16_t>(argc >= 4 ? asInt(arg(3)) : 96);
            const bool hasDark  = argc >= 5 && arg(4).type != Value::Nil;
            const bool hasLight = argc >= 6 && arg(5).type != Value::Nil;
            cmd.color = hasDark ? resolveColor565(host, *this, arg(4)) : 0;
            cmd.bgColor = hasLight ? resolveColor565(host, *this, arg(5)) : 0;
            cmd.flags = static_cast<uint8_t>((hasDark ? 0x02u : 0u) | (hasLight ? 0x01u : 0u));
            dl_.push(cmd);
            return Value::boolean(dl_.qrValid);
        }
        case KbcSys::GfxRgb565: {
            auto clamp8 = [](int32_t v) -> uint8_t {
                return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
            };
            const uint16_t c = ui::rgb565(clamp8(asInt(arg(0))), clamp8(asInt(arg(1))), clamp8(asInt(arg(2))));
            return Value::integer(c);
        }

        // ---------------------------------------------------------------------
        // UI (0x0010..0x0017)
        // ---------------------------------------------------------------------
        case KbcSys::UiToast: {
            char msg[40]{};
            valueToStr(arg(0), msg, sizeof(msg));
            const ToastTone tone = argc >= 2 ? parseTone(*this, arg(1)) : ToastTone::Info;
            host.toast(msg, tone);
            return Value::nil();
        }
        case KbcSys::UiInvalidate:
            dirty_ = true;
            host.invalidate(Dirty::Content);
            return Value::nil();
        case KbcSys::UiHero: {
            char valBuf[40]{};
            char subBuf[48]{};
            valueToStr(arg(0), valBuf, sizeof(valBuf));
            if (argc >= 2 && arg(1).type != Value::Nil) valueToStr(arg(1), subBuf, sizeof(subBuf));
            const uint16_t valOff = dl_.internText(valBuf);
            const uint16_t subOff = dl_.internText(subBuf);
            DrawCmd cmd{};
            cmd.op = DrawOp::Hero;
            cmd.textOff = valOff;
            cmd.p1 = (subOff == 0xFFFFu) ? -1 : static_cast<int16_t>(subOff);
            cmd.w = (argc >= 3 && arg(2).type != Value::Nil) ? static_cast<int16_t>(asInt(arg(2))) : -1;
            if (argc >= 4 && arg(3).type != Value::Nil) {
                cmd.flags = static_cast<uint8_t>(0x04u | (static_cast<uint32_t>(asInt(arg(3))) & 0x03u));
            }
            dl_.push(cmd);
            return Value::nil();
        }
        case KbcSys::UiCard: {
            DrawCmd cmd{};
            cmd.op = DrawOp::Card;
            if (arg(0).type == Value::StrRef) {
                char tBuf[40]{};
                char bBuf[64]{};
                valueToStr(arg(0), tBuf, sizeof(tBuf));
                if (argc >= 2 && arg(1).type != Value::Nil) valueToStr(arg(1), bBuf, sizeof(bBuf));
                cmd.textOff = dl_.internText(tBuf);
                const uint16_t bodyOff = dl_.internText(bBuf);
                cmd.p1 = (bodyOff == 0xFFFFu) ? -1 : static_cast<int16_t>(bodyOff);
                cmd.x = (argc >= 3 && arg(2).type != Value::Nil) ? static_cast<int16_t>(asInt(arg(2))) : 6;
                cmd.y = (argc >= 4 && arg(3).type != Value::Nil) ? static_cast<int16_t>(asInt(arg(3))) : 56;
                cmd.w = (argc >= 5 && arg(4).type != Value::Nil) ? static_cast<int16_t>(asInt(arg(4))) : 228;
                cmd.h = (argc >= 6 && arg(5).type != Value::Nil) ? static_cast<int16_t>(asInt(arg(5))) : 40;
                cmd.flags = 0x02u;
            } else {
                cmd.x = static_cast<int16_t>(asInt(arg(0)));
                cmd.y = static_cast<int16_t>(asInt(arg(1)));
                cmd.w = static_cast<int16_t>(asInt(arg(2)));
                cmd.h = static_cast<int16_t>(asInt(arg(3)));
                cmd.flags = (argc >= 5 && isTruthy(arg(4))) ? 0x01u : 0x00u;
            }
            dl_.push(cmd);
            return Value::nil();
        }
        case KbcSys::UiFooter: {
            char ks[3][12]{};
            char ls[3][16]{};
            uint8_t pairs = 0;
            if (argc == 1) {
                char hintLine[48]{};
                valueToStr(arg(0), hintLine, sizeof(hintLine));
                if (hintLine[0] != '\0') {
                    snprintf(ls[0], sizeof(ls[0]), "%.15s", hintLine);
                    pairs = 1;
                }
            } else {
                for (uint8_t i = 0; i < 3 && (i * 2 + 1) < argc; ++i) {
                    valueToStr(args[i * 2], ks[i], sizeof(ks[i]));
                    valueToStr(args[i * 2 + 1], ls[i], sizeof(ls[i]));
                    ++pairs;
                }
            }
            setCustomFooter(ks[0], ls[0], ks[1], ls[1], ks[2], ls[2], pairs);
            host.invalidate(Dirty::Footer);
            return Value::nil();
        }
        case KbcSys::UiTheme:
            if (argc == 0) return Value::integer(host.services().config.themeIndex);
            return Value::integer(themeColorByToken(host, *this, arg(0)));
        case KbcSys::UiWidth:
            return Value::integer(host.profile().width);
        case KbcSys::UiHeight:
            return Value::integer(host.profile().contentH());

        // ---------------------------------------------------------------------
        // Input (0x001A..0x001D)
        // ---------------------------------------------------------------------
        case KbcSys::InputKind:
            return allocDynStr(actionKindToStr(lastActionKind_));
        case KbcSys::InputCh: {
            if (lastActionCh_ == 0) return allocDynStr("", 0);
            char s[2] = {lastActionCh_, '\0'};
            return allocDynStr(s, 1);
        }
        case KbcSys::InputRepeat:
            return Value::boolean(lastActionRepeat_);
        case KbcSys::InputG0:
            return Value::boolean(digitalRead(BoardPins::kBtnG0) == LOW);

        // ---------------------------------------------------------------------
        // LED (0x0020..0x0022)
        // ---------------------------------------------------------------------
        case KbcSys::LedSet: {
            auto c8 = [](int32_t v) -> uint8_t {
                return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
            };
            const uint8_t r = c8(asInt(arg(0)));
            const uint8_t g = c8(asInt(arg(1)));
            const uint8_t b = c8(asInt(arg(2)));
            if ((r | g | b) != 0) {
                if (!hw_.ledAcquired) {
                    host.applyBrightness(100);
                    hw_.ledAcquired = true;
                }
                neopixelWrite(BoardPins::kRgbLed, r, g, b);
            } else {
                neopixelWrite(BoardPins::kRgbLed, 0, 0, 0);
                if (hw_.ledAcquired) {
                    host.applyBrightness(host.services().config.brightness);
                    hw_.ledAcquired = false;
                }
            }
            return Value::nil();
        }
        case KbcSys::LedHsv: {
            const float h = asFloat(arg(0));
            float s = asFloat(arg(1));
            float v = asFloat(arg(2));
            const bool unitRange = (arg(1).type == Value::Float || arg(2).type == Value::Float) &&
                                   s <= 1.0f && v <= 1.0f;
            if (!unitRange) {
                const float scale = (s > 100.0f || v > 100.0f) ? 255.0f : 100.0f;
                s /= scale;
                v /= scale;
            }
            uint8_t r = 0, g = 0, b = 0;
            hsvToRgb(h, s, v, r, g, b);
            if (!hw_.ledAcquired && (r | g | b) != 0) {
                host.applyBrightness(100);
                hw_.ledAcquired = true;
            }
            neopixelWrite(BoardPins::kRgbLed, r, g, b);
            return Value::nil();
        }
        case KbcSys::LedOff:
            neopixelWrite(BoardPins::kRgbLed, 0, 0, 0);
            if (hw_.ledAcquired) {
                host.applyBrightness(host.services().config.brightness);
                hw_.ledAcquired = false;
            }
            return Value::nil();

        // ---------------------------------------------------------------------
        // Audio & Mic (0x0024..0x0028) — shared I2S_NUM_0
        // ---------------------------------------------------------------------
        case KbcSys::AudioTone: {
            stopMicRx(hal.i2c, hw_.micActive);
            const int32_t hz = asInt(arg(0));
            const int32_t ms = argc >= 2 ? asInt(arg(1)) : 80;
            const int32_t vol = argc >= 3 ? asInt(arg(2)) : 65;
            const uint8_t vClamp = static_cast<uint8_t>(vol < 0 ? 0 : (vol > 100 ? 100 : vol));
            if (!hal.audio.ready()) {
                if (!hal.audio.begin(hal.i2c, vClamp)) return Value::boolean(false);
            } else if (argc >= 3) {
                hal.audio.setVolume(vClamp);
            }
            hw_.audioAcquired = true;
            const uint16_t fClamp = static_cast<uint16_t>(hz < 120 ? 120 : (hz > 12000 ? 12000 : hz));
            const uint16_t dClamp = static_cast<uint16_t>(ms < 10 ? 10 : (ms > 500 ? 500 : ms));
            hal.audio.playTone(fClamp, dClamp);
            return Value::boolean(true);
        }
        case KbcSys::AudioStop:
            hal.audio.end();
            hw_.audioAcquired = false;
            return Value::nil();
        case KbcSys::MicStart: {
            if (hal.audio.ready()) {
                hal.audio.end();
                hw_.audioAcquired = false;
            }
            if (hw_.micActive) return Value::boolean(true);
            if (!hal.probes.es8311) return Value::boolean(false);
            hw_.micActive = startMicRx(hal.i2c);
            return Value::boolean(hw_.micActive);
        }
        case KbcSys::MicLevel: {
            if (!hw_.micActive) return Value::floating(-60.0f);
            int16_t buf[128]{};
            size_t bytesRead = 0;
            if (i2s_read(kMicI2sPort, buf, sizeof(buf), &bytesRead, pdMS_TO_TICKS(8)) != ESP_OK ||
                bytesRead < sizeof(int16_t) * 16) {
                return Value::floating(-60.0f);
            }
            const size_t n = bytesRead / sizeof(int16_t);
            int32_t sum = 0;
            for (size_t i = 0; i < n; ++i) sum += buf[i];
            const float mean = static_cast<float>(sum) / static_cast<float>(n);
            float sq = 0.0f;
            for (size_t i = 0; i < n; ++i) {
                const float d = static_cast<float>(buf[i]) - mean;
                sq += d * d;
            }
            const float rms = sqrtf(sq / static_cast<float>(n));
            if (rms <= 1.0f) return Value::floating(-60.0f);
            float db = 20.0f * log10f(rms / 32768.0f);
            if (db < -60.0f) db = -60.0f;
            if (db > 0.0f) db = 0.0f;
            return Value::floating(db);
        }
        case KbcSys::MicStop:
            stopMicRx(hal.i2c, hw_.micActive);
            return Value::nil();

        // ---------------------------------------------------------------------
        // IR TX (0x002A..0x002C)
        // ---------------------------------------------------------------------
        case KbcSys::IrNec:
        case KbcSys::IrSamsung: {
            if (!hw_.irTx.isReady() && !hw_.irTx.begin(BoardPins::kIrTx)) {
                return Value::boolean(false);
            }
            const ir::Protocol proto = (sysId == KbcSys::IrSamsung) ? ir::Protocol::Samsung : ir::Protocol::Nec;
            const ir::Code code{
                proto,
                static_cast<uint16_t>(asInt(arg(0))),
                static_cast<uint8_t>(asInt(arg(1))),
            };
            const uint8_t frames = argc >= 3 ? static_cast<uint8_t>(asInt(arg(2))) : 1;
            return Value::boolean(hw_.irTx.send(code, frames, false));
        }
        case KbcSys::IrSony: {
            if (!hw_.irTx.isReady() && !hw_.irTx.begin(BoardPins::kIrTx)) {
                return Value::boolean(false);
            }
            const uint32_t data = static_cast<uint32_t>(asInt(arg(0)));
            const int32_t bits = argc >= 2 ? asInt(arg(1)) : 12;
            ir::Protocol proto = ir::Protocol::Sony;
            uint16_t addrMask = 0x1Fu;
            if (bits == 15) {
                proto = ir::Protocol::Sony15;
                addrMask = 0xFFu;
            } else if (bits != 12) {
                return Value::boolean(false);
            }
            const ir::Code code{
                proto,
                static_cast<uint16_t>((data >> 7) & addrMask),
                static_cast<uint8_t>(data & 0x7Fu),
            };
            return Value::boolean(hw_.irTx.send(code, 1, false));
        }

        // ---------------------------------------------------------------------
        // IMU BMI270 (0x0030..0x0038)
        // ---------------------------------------------------------------------
        case KbcSys::ImuOk:
            return Value::boolean(ensureImuSample(hw_, hal.i2c, host.nowMs()));
        case KbcSys::ImuAx:
            ensureImuSample(hw_, hal.i2c, host.nowMs());
            return Value::floating(hw_.imuSample.ax);
        case KbcSys::ImuAy:
            ensureImuSample(hw_, hal.i2c, host.nowMs());
            return Value::floating(hw_.imuSample.ay);
        case KbcSys::ImuAz:
            ensureImuSample(hw_, hal.i2c, host.nowMs());
            return Value::floating(hw_.imuSample.az);
        case KbcSys::ImuPitch:
            ensureImuSample(hw_, hal.i2c, host.nowMs());
            return Value::floating(hw_.imuSample.pitchDeg);
        case KbcSys::ImuRoll:
            ensureImuSample(hw_, hal.i2c, host.nowMs());
            return Value::floating(hw_.imuSample.rollDeg);
        case KbcSys::ImuGx:
            ensureImuSample(hw_, hal.i2c, host.nowMs());
            return Value::floating(hw_.imuSample.gx);
        case KbcSys::ImuGy:
            ensureImuSample(hw_, hal.i2c, host.nowMs());
            return Value::floating(hw_.imuSample.gy);
        case KbcSys::ImuGz:
            ensureImuSample(hw_, hal.i2c, host.nowMs());
            return Value::floating(hw_.imuSample.gz);

        // ---------------------------------------------------------------------
        // Power (0x003A..0x003D)
        // ---------------------------------------------------------------------
        case KbcSys::PowerPct:
            return Value::integer(hal.power.telemetry().percent);
        case KbcSys::PowerMv:
            return Value::integer(hal.power.telemetry().filteredMv);
        case KbcSys::PowerCharging: {
            const auto st = hal.power.telemetry().state;
            return Value::boolean(st == PowerState::Charging || st == PowerState::UsbOrFull);
        }
        case KbcSys::PowerKeepAwake:
            keepAwake_ = argc >= 1 ? isTruthy(arg(0)) : true;
            return Value::boolean(keepAwake_);

        // ---------------------------------------------------------------------
        // Sys & Store (0x0040..0x0045)
        // ---------------------------------------------------------------------
        case KbcSys::SysMillis:
            return Value::integer(static_cast<int32_t>(millis() - debug.pauseTime));
        case KbcSys::SysHeapFree:
            return Value::integer(static_cast<int32_t>(ESP.getFreeHeap()));
        case KbcSys::SysFw:
            return allocDynStr(FirmwareInfo::kVersion);
        case KbcSys::SysExit:
            requestStop();
            return Value::nil();
        case KbcSys::StoreGet: {
            char key[48]{};
            char val[96]{};
            valueToStr(arg(0), key, sizeof(key));
            if (kvGet(slug_, key, val, sizeof(val))) {
                return allocDynStr(val);
            }
            return argc >= 2 ? arg(1) : Value::nil();
        }
        case KbcSys::StoreSet: {
            char key[48]{};
            char val[96]{};
            valueToStr(arg(0), key, sizeof(key));
            const bool removeKey = (argc < 2 || arg(1).type == Value::Nil);
            if (!removeKey) valueToStr(arg(1), val, sizeof(val));
            return Value::boolean(kvSet(slug_, key, val, removeKey));
        }

        // ---------------------------------------------------------------------
        // Math & Str (0x0048..0x0053)
        // ---------------------------------------------------------------------
        case KbcSys::MathSin:
            return Value::floating(sinf(asFloat(arg(0))));
        case KbcSys::MathCos:
            return Value::floating(cosf(asFloat(arg(0))));
        case KbcSys::MathSqrt: {
            const float x = asFloat(arg(0));
            return Value::floating(x > 0.0f ? sqrtf(x) : 0.0f);
        }
        case KbcSys::MathAbs: {
            if (arg(0).type == Value::Float) return Value::floating(fabsf(arg(0).f));
            const int32_t v = asInt(arg(0));
            return Value::integer(v < 0 ? (v == INT32_MIN ? INT32_MAX : -v) : v);
        }
        case KbcSys::MathMin:
            if (arg(0).type == Value::Float || arg(1).type == Value::Float) {
                const float a = asFloat(arg(0)), b = asFloat(arg(1));
                return Value::floating(a < b ? a : b);
            }
            {
                const int32_t a = asInt(arg(0)), b = asInt(arg(1));
                return Value::integer(a < b ? a : b);
            }
        case KbcSys::MathMax:
            if (arg(0).type == Value::Float || arg(1).type == Value::Float) {
                const float a = asFloat(arg(0)), b = asFloat(arg(1));
                return Value::floating(a > b ? a : b);
            }
            {
                const int32_t a = asInt(arg(0)), b = asInt(arg(1));
                return Value::integer(a > b ? a : b);
            }
        case KbcSys::MathRand: {
            const uint32_t r = esp_random();
            if (argc == 0) {
                return Value::floating(static_cast<float>(r >> 8) / 16777216.0f);
            }
            if (argc == 1) {
                const int32_t n = asInt(arg(0));
                if (n <= 1) return Value::integer(0);
                return Value::integer(static_cast<int32_t>(r % static_cast<uint32_t>(n)));
            }
            const int32_t lo = asInt(arg(0));
            const int32_t hi = asInt(arg(1));
            if (hi <= lo) return Value::integer(lo);
            const uint32_t span = static_cast<uint32_t>(hi - lo) + 1u;
            return Value::integer(lo + static_cast<int32_t>(r % span));
        }
        case KbcSys::MathFloor:
            return Value::integer(static_cast<int32_t>(floorf(asFloat(arg(0)))));
        case KbcSys::StrLen:
            if (arg(0).type == Value::ArrRef) {
                const VmArray* arr = getArray(arg(0));
                return Value::integer(arr ? arr->len : 0);
            }
            if (arg(0).type == Value::StrRef) {
                return Value::integer(static_cast<int32_t>(strlen(resolveStr(arg(0)))));
            }
            return Value::integer(0);
        case KbcSys::StrSub: {
            const char* s = resolveStr(arg(0));
            const size_t slen = strlen(s);
            int32_t startCp = argc >= 2 ? asInt(arg(1)) : 0;
            if (startCp < 0) startCp = 0;
            const size_t startByte = utf8ByteOffset(s, startCp);
            if (startByte >= slen) return allocDynStr("", 0);
            if (argc < 3) {
                return allocDynStr(s + startByte, slen - startByte);
            }
            const int32_t reqCp = asInt(arg(2));
            if (reqCp <= 0) return allocDynStr("", 0);
            const size_t takeBytes = utf8ByteOffset(s + startByte, reqCp);
            return allocDynStr(s + startByte, takeBytes);
        }
        case KbcSys::StrNum: {
            const Value v = arg(0);
            if (v.type == Value::Int || v.type == Value::Float) return v;
            if (v.type == Value::Bool) return Value::integer(v.i ? 1 : 0);
            if (v.type != Value::StrRef) return Value::nil();
            const char* s = resolveStr(v);
            if (!s || !s[0]) return Value::nil();
            char* endp = nullptr;
            if (strchr(s, '.') || strchr(s, 'e') || strchr(s, 'E')) {
                const float f = strtof(s, &endp);
                return (endp != s) ? Value::floating(f) : Value::nil();
            }
            const long iv = strtol(s, &endp, 0);
            return (endp != s) ? Value::integer(static_cast<int32_t>(iv)) : Value::nil();
        }
        case KbcSys::StrStr: {
            char buf[96]{};
            valueToStr(arg(0), buf, sizeof(buf));
            return allocDynStr(buf);
        }

        // ---------------------------------------------------------------------
        // Grove GPIO (allowlisted G1/G2) & I2C (Wire1 G2/G1) (0x0058..0x005E)
        // ---------------------------------------------------------------------
        case KbcSys::GpioMode: {
            const int32_t pin = asInt(arg(0));
            if (!isGrovePin(pin)) return Value::boolean(false);
            if (hw_.groveBusReady) {
                hw_.groveBus.end();
                hw_.groveBusReady = false;
            }
            uint8_t mode = INPUT;
            if (arg(1).type == Value::StrRef) {
                const char* m = resolveStr(arg(1));
                if (strcasecmp(m, "out") == 0 || strcasecmp(m, "output") == 0) mode = OUTPUT;
                else if (strcasecmp(m, "pullup") == 0) mode = INPUT_PULLUP;
            } else {
                const int32_t m = asInt(arg(1));
                if (m == 1) mode = OUTPUT;
                else if (m == 2) mode = INPUT_PULLUP;
            }
            pinMode(static_cast<uint8_t>(pin), mode);
            hw_.groveGpioMask |= (pin == BoardPins::kGroveScl) ? 0x01u : 0x02u;
            return Value::boolean(true);
        }
        case KbcSys::GpioRead: {
            const int32_t pin = asInt(arg(0));
            if (!isGrovePin(pin)) return Value::integer(-1);
            return Value::integer(digitalRead(static_cast<uint8_t>(pin)));
        }
        case KbcSys::GpioWrite: {
            const int32_t pin = asInt(arg(0));
            if (!isGrovePin(pin)) return Value::boolean(false);
            digitalWrite(static_cast<uint8_t>(pin), isTruthy(arg(1)) ? HIGH : LOW);
            hw_.groveGpioMask |= (pin == BoardPins::kGroveScl) ? 0x01u : 0x02u;
            return Value::boolean(true);
        }
        case KbcSys::GpioAdc: {
            const int32_t pin = asInt(arg(0));
            if (!isGrovePin(pin)) return Value::integer(-1);
            return Value::integer(static_cast<int32_t>(analogReadMilliVolts(static_cast<uint8_t>(pin))));
        }
        case KbcSys::I2cProbe: {
            if (!ensureGroveI2c(hw_)) return Value::boolean(false);
            return Value::boolean(hw_.groveBus.probe(static_cast<uint8_t>(asInt(arg(0)))));
        }
        case KbcSys::I2cRead: {
            if (!ensureGroveI2c(hw_)) return Value::integer(-1);
            const uint8_t addr = static_cast<uint8_t>(asInt(arg(0)));
            const uint8_t reg  = static_cast<uint8_t>(asInt(arg(1)));
            if (argc >= 3 && asInt(arg(2)) > 1) {
                int32_t req = asInt(arg(2));
                if (req > static_cast<int32_t>(kMaxArrayLen)) req = static_cast<int32_t>(kMaxArrayLen);
                uint8_t buf[kMaxArrayLen]{};
                const size_t got = hw_.groveBus.readRegs(addr, reg, buf, static_cast<size_t>(req));
                if (got == 0) return Value::nil();
                const Value arrVal = allocArray(static_cast<uint8_t>(got));
                if (VmArray* arr = getArray(arrVal)) {
                    for (size_t i = 0; i < got; ++i) arr->items[i] = Value::integer(buf[i]);
                }
                return arrVal;
            }
            const auto res = hw_.groveBus.readReg8(addr, reg);
            return Value::integer(res.ok() ? res.value : -1);
        }
        case KbcSys::I2cWrite: {
            if (!ensureGroveI2c(hw_)) return Value::boolean(false);
            const Error err = hw_.groveBus.writeReg8(static_cast<uint8_t>(asInt(arg(0))),
                                                     static_cast<uint8_t>(asInt(arg(1))),
                                                     static_cast<uint8_t>(asInt(arg(2))));
            return Value::boolean(err == Error::None);
        }

        // ---------------------------------------------------------------------
        // Radio & HID (0x0060..0x006D)
        // ---------------------------------------------------------------------
        case KbcSys::WifiConnected:
            return Value::boolean(host.services().net.isConnected());
        case KbcSys::WifiRssi:
            return Value::integer(host.services().net.isConnected() ? WiFi.RSSI() : -127);
        case KbcSys::WifiIp:
            return allocDynStr(host.services().net.isConnected() ? host.services().net.currentIp() : "");
        case KbcSys::WifiScan: {
            const bool asyncMode = (argc >= 1 && isTruthy(arg(0)));
            if (hw_.wifiScanBusy) {
                uint8_t st = 0;
                if (NetService::isScanDone(hw_.wifiScanSeq, st)) {
                    hw_.wifiScanBusy = false;
                    if (st == 0) collectWifiResults(hw_);
                    return Value::integer(hw_.wifiApCount);
                }
                return Value::integer(-1);
            }

            // Yield BLE before WiFi scan on single 2.4 GHz radio.
            if (hal.hid.isBleActive()) {
                hal.hid.stopBle();
                hal.hid.setActiveTransport(HidTransport::None);
            }
            releaseBle(host, hw_);

            host.services().net.suspendAutoConnect(true);
            hw_.wifiAcquired = true;

            const wifi_mode_t curMode = WiFi.getMode();
            if (curMode != WIFI_STA && curMode != WIFI_AP_STA) {
                if (!WiFi.mode(WIFI_STA)) return Value::integer(0);
            }
            if (!NetService::waitForStaReady(800)) return Value::integer(0);
            if (WiFi.status() != WL_CONNECTED) {
                host.services().net.abortConnectingForScan();
            }

            WiFi.scanDelete();
            esp_wifi_clear_ap_list();
            NetService::clearScanDone();
            hw_.wifiScanSeq = NetService::currentScanSeq() + 1u;

            wifi_scan_config_t cfg{};
            cfg.show_hidden = true;
            cfg.scan_type = WIFI_SCAN_TYPE_ACTIVE;
            cfg.scan_time.active.min = 35;
            cfg.scan_time.active.max = 65;
            if (esp_wifi_scan_start(&cfg, false) != ESP_OK) {
                return Value::integer(0);
            }
            hw_.wifiScanBusy = true;
            if (asyncMode) return Value::integer(-1);

            const uint32_t start = millis();
            uint8_t st = 0;
            while ((millis() - start) < 1800u) {
                if (digitalRead(BoardPins::kBtnG0) == LOW) {
                    esp_wifi_scan_stop();
                    hw_.wifiScanBusy = false;
                    requestStop();
                    return Value::integer(0);
                }
                if (NetService::isScanDone(hw_.wifiScanSeq, st)) {
                    hw_.wifiScanBusy = false;
                    if (st == 0) collectWifiResults(hw_);
                    return Value::integer(hw_.wifiApCount);
                }
                delay(15);
            }
            esp_wifi_scan_stop();
            hw_.wifiScanBusy = false;
            return Value::integer(0);
        }
        case KbcSys::WifiSsid: {
            const int32_t idx = asInt(arg(0));
            if (idx < 0 || static_cast<uint8_t>(idx) >= hw_.wifiApCount) {
                return allocDynStr("", 0);
            }
            return allocDynStr(hw_.wifiAps[idx].ssid);
        }
        case KbcSys::WifiApRssi: {
            const int32_t idx = asInt(arg(0));
            if (idx < 0 || static_cast<uint8_t>(idx) >= hw_.wifiApCount) {
                return Value::integer(-127);
            }
            return Value::integer(hw_.wifiAps[idx].rssi);
        }
        case KbcSys::BleAdv: {
            stopWifiScanState(host, hw_);
            if (hal.hid.isBleActive()) {
                hal.hid.stopBle();
                hal.hid.setActiveTransport(HidTransport::None);
            }

            if (arg(0).type == Value::StrRef) {
                const char* mode = resolveStr(arg(0));
                if (strcasecmp(mode, "apple") == 0 || strcasecmp(mode, "airpods") == 0) {
                    releaseBle(host, hw_);
                    const uint8_t pct = argc >= 2 ? static_cast<uint8_t>(asInt(arg(1))) : 85;
                    hw_.bleSpoofAcquired = host.services().bleSpoof.start(BleSpoofProfile::Apple, pct, 0);
                    return Value::boolean(hw_.bleSpoofAcquired);
                }
                if (strcasecmp(mode, "android") == 0 || strcasecmp(mode, "fastpair") == 0) {
                    releaseBle(host, hw_);
                    const uint8_t model = argc >= 2 ? static_cast<uint8_t>(asInt(arg(1))) : 0;
                    hw_.bleSpoofAcquired = host.services().bleSpoof.start(BleSpoofProfile::Android, 85, model);
                    return Value::boolean(hw_.bleSpoofAcquired);
                }
            }

            if (hw_.bleSpoofAcquired) {
                host.services().bleSpoof.stop();
                hw_.bleSpoofAcquired = false;
            }
            char nameBuf[25] = "Krax-Beacon";
            if (argc >= 1 && arg(0).type == Value::StrRef) {
                const char* s = resolveStr(arg(0));
                if (s && s[0]) snprintf(nameBuf, sizeof(nameBuf), "%s", s);
            }
            if (!hw_.bleCustomActive) {
                NimBLEDevice::init(nameBuf);
                NimBLEDevice::setPower(ESP_PWR_LVL_P6);
                hw_.bleCustomActive = true;
            }
            auto* adv = NimBLEDevice::getAdvertising();
            if (!adv) return Value::boolean(false);
            if (adv->isAdvertising()) adv->stop();

            NimBLEAdvertisementData advData;
            if (arg(0).type == Value::ArrRef) {
                if (const VmArray* arr = getArray(arg(0))) {
                    uint8_t raw[31]{};
                    const size_t n = arr->len <= 31 ? arr->len : 31;
                    for (size_t i = 0; i < n; ++i) raw[i] = static_cast<uint8_t>(asInt(arr->items[i]));
                    advData.addData(reinterpret_cast<char*>(raw), n);
                }
            } else {
                advData.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
                advData.setName(nameBuf);
            }
            adv->setScanResponse(false);
            adv->setAdvertisementType(BLE_GAP_CONN_MODE_NON);
            adv->setAdvertisementData(advData);
            return Value::boolean(adv->start());
        }
        case KbcSys::BleStop:
            releaseBle(host, hw_);
            return Value::nil();
        case KbcSys::HidReady:
            return Value::boolean(ensureActiveHid(hal, hw_));
        case KbcSys::HidType: {
            if (!ensureActiveHid(hal, hw_)) return Value::boolean(false);
            char text[256]{};
            valueToStr(arg(0), text, sizeof(text));
            for (size_t i = 0; text[i] != '\0'; ++i) {
                if (digitalRead(BoardPins::kBtnG0) == LOW) {
                    requestStop();
                    hal.hid.releaseAll();
                    return Value::boolean(false);
                }
                hal.hid.sendChar(text[i]);
            }
            return Value::boolean(true);
        }
        case KbcSys::HidKey: {
            if (!ensureActiveHid(hal, hw_)) return Value::boolean(false);
            const uint8_t mods = argc >= 2 ? static_cast<uint8_t>(asInt(arg(1))) : 0;
            if (arg(0).type == Value::StrRef) {
                uint8_t ascii = 0;
                const uint8_t usage = lookupNamedHidKey(resolveStr(arg(0)), ascii);
                if (usage != 0) return Value::boolean(hal.hid.sendKey(mods, usage));
                if (ascii != 0) {
                    if (mods == 0) return Value::boolean(hal.hid.sendChar(static_cast<char>(ascii)));
                    const char lc = static_cast<char>(tolower(ascii));
                    if (lc >= 'a' && lc <= 'z') {
                        return Value::boolean(hal.hid.sendKey(mods, static_cast<uint8_t>(0x04u + (lc - 'a'))));
                    }
                }
                return Value::boolean(false);
            }
            return Value::boolean(hal.hid.sendKey(mods, static_cast<uint8_t>(asInt(arg(0)))));
        }
        case KbcSys::HidMouse: {
            if (!ensureActiveHid(hal, hw_)) return Value::boolean(false);
            auto clampI8 = [](int32_t v) -> int8_t {
                return static_cast<int8_t>(v < -127 ? -127 : (v > 127 ? 127 : v));
            };
            const int8_t dx = clampI8(asInt(arg(0)));
            const int8_t dy = clampI8(asInt(arg(1)));
            const int8_t wh = argc >= 3 ? clampI8(asInt(arg(2))) : 0;
            const uint8_t btn = argc >= 4 ? static_cast<uint8_t>(asInt(arg(3))) : 0;
            return Value::boolean(hal.hid.sendMouse(dx, dy, wh, btn));
        }

        default:
            return Value::nil();
    }
}

} // namespace krax::vm
