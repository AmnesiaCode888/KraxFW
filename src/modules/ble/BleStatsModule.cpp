#include "BleStatsModule.hpp"
#include "ui/Layout.hpp"
#include <NimBLEDevice.h>
#include <cstdio>

namespace krax {

void BleStatsModule::onEnter(AppContext& ctx) {
    ctx.hal.hid.stopBle();
    ctx.hal.hid.setActiveTransport(HidTransport::None);
    NimBLEDevice::init("");
    NimBLEDevice::setPower(ESP_PWR_LVL_P6);
    startScan(ctx);
}

void BleStatsModule::startScan(AppContext& ctx) {
    auto* scan = NimBLEDevice::getScan();
    scan->stop();
    scan->clearResults();
    scan->setActiveScan(true);
    scan->setInterval(80);
    scan->setWindow(60);

    total_ = named_ = pubAddr_ = strong_ = medium_ = weak_ = 0;
    bestRssi_ = -127;
    bestName_[0] = '\0';
    scanning_ = true;
    scanStartMs_ = millis();
    scan->start(3, nullptr, false);
    ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
}

void BleStatsModule::collect() {
    auto* scan = NimBLEDevice::getScan();
    auto res = scan->getResults();
    const int n = res.getCount();
    total_ = static_cast<uint16_t>(n > 0 ? n : 0);
    named_ = pubAddr_ = strong_ = medium_ = weak_ = 0;
    bestRssi_ = -127;
    bestName_[0] = '\0';

    for (int i = 0; i < n; ++i) {
        auto dev = res.getDevice(i);
        const int8_t rssi = static_cast<int8_t>(dev.getRSSI());
        if (dev.haveName() && !dev.getName().empty()) ++named_;
        if (dev.getAddressType() == 0) ++pubAddr_;
        if (rssi >= -58) ++strong_;
        else if (rssi >= -78) ++medium_;
        else ++weak_;
        if (rssi > bestRssi_) {
            bestRssi_ = rssi;
            if (dev.haveName() && !dev.getName().empty()) {
                snprintf(bestName_, sizeof(bestName_), "%s", dev.getName().c_str());
            } else {
                snprintf(bestName_, sizeof(bestName_), "%s", dev.getAddress().toString().c_str());
            }
        }
    }
    scan->clearResults();
    scanning_ = false;
}

bool BleStatsModule::statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const {
    const auto& t = ctx.getTheme(ctx.config);
    outColor = scanning_ ? t.accentBright : t.ok;
    if (scanning_) snprintf(out, maxLen, "SCAN");
    else snprintf(out, maxLen, "%u DEV", static_cast<unsigned>(total_));
    return true;
}

int8_t BleStatsModule::scanRailPhase(uint32_t nowMs) const {
    if (!scanning_) return -1;
    const uint32_t p = (nowMs / 10u) % 200u;
    return static_cast<int8_t>(p <= 100u ? p : 200u - p);
}

void BleStatsModule::onTick(AppContext& ctx, uint32_t nowMs) {
    if (!scanning_) return;
    auto* scan = NimBLEDevice::getScan();
    if (!scan->isScanning() || (nowMs - scanStartMs_) > 4200u) {
        scan->stop();
        collect();
        ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
    }
}

ModuleResult BleStatsModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (ev.isBack()) return ModuleResult::Exit;
    if (ev.isPressOrRepeat() && (ev.code == KeyCode::Enter || ev.code == KeyCode::Space || ev.code == KeyCode::Tab)) {
        if (!scanning_) startScan(ctx);
    }
    return ModuleResult::Stay;
}

void BleStatsModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);
    const ui::Rect card{8, ui::Layout::kContentY + 6, ui::Layout::kW - 16, 90};
    ui::drawCard(p, t, card, false, 8);

    if (scanning_) {
        p.drawTextMidCentered("Analyzing BLE spectrum...", ui::Layout::kW / 2, card.midY(),
                              t.accentBright, ui::FontRole::Body);
        return;
    }

    char buf[32];
    snprintf(buf, sizeof(buf), "%u total  (%u named)", total_, named_);
    ui::drawKeyValueRow(p, t, card.x + 10, static_cast<int16_t>(card.y + 13), card.w - 20, "Devices", buf, t.textPrimary);

    snprintf(buf, sizeof(buf), "%u pub / %u rnd", pubAddr_, total_ >= pubAddr_ ? (total_ - pubAddr_) : 0);
    ui::drawKeyValueRow(p, t, card.x + 10, static_cast<int16_t>(card.y + 27), card.w - 20, "Addr Type", buf, t.textSecondary);

    // 3-bucket signal distribution bars
    const uint16_t denom = total_ > 0 ? total_ : 1;
    const uint8_t pS = static_cast<uint8_t>((strong_ * 100u) / denom);
    const uint8_t pM = static_cast<uint8_t>((medium_ * 100u) / denom);
    const uint8_t pW = static_cast<uint8_t>((weak_ * 100u) / denom);

    p.drawTextMidLeft("Near", static_cast<int16_t>(card.x + 10), static_cast<int16_t>(card.y + 44), t.ok, ui::FontRole::Micro);
    ui::drawProgressBar(p, t, {static_cast<int16_t>(card.x + 42), static_cast<int16_t>(card.y + 41), static_cast<int16_t>(card.w - 82), 6}, pS, t.ok);
    snprintf(buf, sizeof(buf), "%u", strong_);
    p.drawTextMidRight(buf, static_cast<int16_t>(card.right() - 10), static_cast<int16_t>(card.y + 44), t.textPrimary, ui::FontRole::Micro);

    p.drawTextMidLeft("Mid", static_cast<int16_t>(card.x + 10), static_cast<int16_t>(card.y + 56), t.accentBright, ui::FontRole::Micro);
    ui::drawProgressBar(p, t, {static_cast<int16_t>(card.x + 42), static_cast<int16_t>(card.y + 53), static_cast<int16_t>(card.w - 82), 6}, pM, t.accentBright);
    snprintf(buf, sizeof(buf), "%u", medium_);
    p.drawTextMidRight(buf, static_cast<int16_t>(card.right() - 10), static_cast<int16_t>(card.y + 56), t.textPrimary, ui::FontRole::Micro);

    p.drawTextMidLeft("Far", static_cast<int16_t>(card.x + 10), static_cast<int16_t>(card.y + 68), t.warn, ui::FontRole::Micro);
    ui::drawProgressBar(p, t, {static_cast<int16_t>(card.x + 42), static_cast<int16_t>(card.y + 65), static_cast<int16_t>(card.w - 82), 6}, pW, t.warn);
    snprintf(buf, sizeof(buf), "%u", weak_);
    p.drawTextMidRight(buf, static_cast<int16_t>(card.right() - 10), static_cast<int16_t>(card.y + 68), t.textPrimary, ui::FontRole::Micro);

    if (total_ > 0) {
        char pbuf[40];
        snprintf(pbuf, sizeof(pbuf), "Peak: %s (%d)", bestName_, static_cast<int>(bestRssi_));
        p.drawTextEllipsized(pbuf, static_cast<int16_t>(card.x + 10), static_cast<int16_t>(card.bottom() - 8),
                             static_cast<int16_t>(card.w - 20), t.textDim, ui::FontRole::Micro);
    }
}

void BleStatsModule::onExit(AppContext& ctx) {
    (void)ctx;
    if (auto* scan = NimBLEDevice::getScan()) {
        scan->stop();
        scan->clearResults();
    }
    NimBLEDevice::deinit(true);
}

const ui::KeyHint* BleStatsModule::footerHints(size_t& outCount) const {
    static constexpr ui::KeyHint kHints[] = {{"Ent", "Rescan"}, {"Esc", "Back"}};
    outCount = 2;
    return kHints;
}

} // namespace krax
