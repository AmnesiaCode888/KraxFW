#include "BleStatsModule.hpp"
#include "core/AnimMath.hpp"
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
    sceneFrame_ = 0;
    scan->start(3, nullptr, false);
    ctx.requestDirty(Dirty::StatusBar | Dirty::Content | Dirty::Footer);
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
    return pingPongPhase(nowMs - scanStartMs_);
}

void BleStatsModule::onTick(AppContext& ctx, uint32_t nowMs) {
    if (!scanning_) return;
    auto* scan = NimBLEDevice::getScan();
    if (!scan->isScanning() || (nowMs - scanStartMs_) > 4200u) {
        scan->stop();
        collect();
        ctx.requestDirty(Dirty::StatusBar | Dirty::Content | Dirty::Footer);
    } else {
        const auto frame = stepPhase(nowMs - scanStartMs_, 100u, 12u);
        if (frame != sceneFrame_) {
            sceneFrame_ = frame;
            ctx.requestDirty(Dirty::Content);
        }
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

    if (scanning_) {
        ui::drawConnectScene(p, t, ui::ConnectScene::BleScan,
                             "Analyzing BLE...", "Sampling nearby spectrum", nullptr,
                             sceneFrame_);
        return;
    }

    const int16_t topY = static_cast<int16_t>(ui::Layout::kContentY + 5);
    const ui::Rect summaryCard{6, topY, ui::Layout::kW - 12, 36};
    if (p.intersects(summaryCard.y, summaryCard.h)) {
        ui::drawCard(p, t, summaryCard);
        char buf[32];
        snprintf(buf, sizeof(buf), "%u total  (%u named)", total_, named_);
        ui::drawKeyValueRow(p, t, summaryCard.x + 11, static_cast<int16_t>(summaryCard.y + 12),
                            summaryCard.w - 22, "Devices", buf, t.textPrimary);

        snprintf(buf, sizeof(buf), "%u pub / %u rnd", pubAddr_, total_ >= pubAddr_ ? (total_ - pubAddr_) : 0);
        ui::drawKeyValueRow(p, t, summaryCard.x + 11, static_cast<int16_t>(summaryCard.y + 26),
                            summaryCard.w - 22, "Addr Type", buf, t.textSecondary);
    }

    const ui::Rect distCard{6, static_cast<int16_t>(topY + 42), ui::Layout::kW - 12, 54};
    if (p.intersects(distCard.y, distCard.h)) {
        ui::drawCard(p, t, distCard);
        const uint16_t denom = total_ > 0 ? total_ : 1;
        const int16_t lx = static_cast<int16_t>(distCard.x + 11);
        const int16_t rx = static_cast<int16_t>(distCard.right() - 11);
        const int16_t barX = static_cast<int16_t>(lx + 34);
        const int16_t barW = static_cast<int16_t>(distCard.w - 86);

        struct Bucket { const char* name; uint16_t count; uint16_t col; };
        const Bucket buckets[3] = {
            {"Near", strong_, t.ok},
            {"Mid",  medium_, t.accentBright},
            {"Far",  weak_,   t.warn},
        };
        char buf[16];
        for (int i = 0; i < 3; ++i) {
            const int16_t cy = static_cast<int16_t>(distCard.y + 12 + i * 15);
            if (!p.intersects(static_cast<int16_t>(cy - 7), 14)) continue;
            const uint8_t pct = static_cast<uint8_t>((buckets[i].count * 100u) / denom);
            p.drawTextMidLeft(buckets[i].name, lx, cy, buckets[i].col, ui::FontRole::Micro);
            ui::drawProgressBar(p, t, {barX, static_cast<int16_t>(cy - 3), barW, 6}, pct, buckets[i].col);
            snprintf(buf, sizeof(buf), "%u", buckets[i].count);
            p.drawTextMidRight(buf, rx, cy, t.textPrimary, ui::FontRole::Mono);
        }
    }

    if (total_ > 0 && p.intersects(static_cast<int16_t>(topY + 98), 16)) {
        char pbuf[40];
        snprintf(pbuf, sizeof(pbuf), "Peak: %s (%d dBm)", bestName_, static_cast<int>(bestRssi_));
        p.drawTextEllipsized(pbuf, 12, static_cast<int16_t>(topY + 100), ui::Layout::kW - 24,
                             t.textDim, ui::FontRole::Micro);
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
    if (scanning_) {
        static constexpr ui::KeyHint cancel[] = {{"Esc", "Cancel"}};
        outCount = 1;
        return cancel;
    }
    static constexpr ui::KeyHint kHints[] = {{"Ent", "Rescan"}, {"Esc", "Back"}};
    outCount = 2;
    return kHints;
}

} // namespace krax
