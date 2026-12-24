#include "BleScanModule.hpp"
#include "core/FinderModel.hpp"
#include "core/LanModel.hpp"
#include "ui/Layout.hpp"
#include <NimBLEDevice.h>
#include <cstdio>
#include <cstring>

namespace krax {

namespace {
int8_t pingPongPhase(uint32_t elapsedMs) {
    const uint32_t p = (elapsedMs / 10u) % 200u;
    return static_cast<int8_t>(p <= 100u ? p : 200u - p);
}

void copyBleMac(const NimBLEAddress& addr, uint8_t out[6]) {
    const uint8_t* m = addr.getNative();
    for (int i = 0; i < 6; ++i) out[i] = m[5 - i];
}
} // namespace

void BleScanModule::onEnter(AppContext& ctx) {
    ctx.hal.hid.stopBle();
    ctx.hal.hid.setActiveTransport(HidTransport::None);

    NimBLEDevice::init("");
    NimBLEDevice::setPower(ESP_PWR_LVL_P6);
    detailView_ = false;
    startScan(ctx);
}

bool BleScanModule::statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const {
    const auto& t = ctx.getTheme(ctx.config);
    if (scanning_) {
        outColor = t.accentBright;
        snprintf(out, maxLen, "SCAN");
        return true;
    }
    if (count_ > 0) {
        outColor = t.accentBright;
        snprintf(out, maxLen, "%u", static_cast<unsigned>(count_));
        return true;
    }
    return false;
}

int8_t BleScanModule::scanRailPhase(uint32_t nowMs) const {
    if (!scanning_) return -1;
    return pingPongPhase(nowMs - scanStartMs_);
}

void BleScanModule::startScan(AppContext& ctx) {
    auto* scan = NimBLEDevice::getScan();
    scan->stop();
    scan->clearResults();
    scan->setActiveScan(true);
    scan->setInterval(80);
    scan->setWindow(60);

    count_ = 0;
    scanning_ = true;
    detailView_ = false;
    scanStartMs_ = millis();
    lastElapsedSec_ = 0;
    scan->start(3, nullptr, false);
    ctx.requestDirty(Dirty::All);
}

void BleScanModule::collectResults() {
    auto* scan = NimBLEDevice::getScan();
    auto res = scan->getResults();
    const int n = res.getCount();
    count_ = 0;

    for (int i = 0; i < n && count_ < kMaxDevices; ++i) {
        auto dev = res.getDevice(i);
        auto& dst = items_[count_];
        dst = BleItem{};
        copyBleMac(dev.getAddress(), dst.mac);
        dst.rssi = static_cast<int8_t>(dev.getRSSI());
        dst.addrType = static_cast<uint8_t>(dev.getAddressType());

        const std::string advName = dev.haveName() ? dev.getName() : "";
        dst.named = !advName.empty();

        DeviceSignals sig{};
        memcpy(sig.mac, dst.mac, 6);
        sig.macValid = true;
        sig.randomMac = (dst.addrType != 0);
        sig.name = dst.named ? advName.c_str() : nullptr;

        std::string mfg;
        if (dev.haveManufacturerData()) {
            mfg = dev.getManufacturerData();
            if (mfg.size() >= 2) {
                sig.hasMfg = true;
                sig.mfgId = static_cast<uint16_t>(static_cast<uint8_t>(mfg[0]) |
                                                  (static_cast<uint16_t>(static_cast<uint8_t>(mfg[1])) << 8));
                dst.mfgId = sig.mfgId;
                if (mfg.size() > 2) {
                    sig.mfgData = reinterpret_cast<const uint8_t*>(mfg.data() + 2);
                    sig.mfgLen = static_cast<uint8_t>(mfg.size() - 2);
                }
            }
        }

        uint16_t uuids[6]{};
        uint8_t uCount = 0;
        const int nSvc = dev.getServiceUUIDCount();
        for (int s = 0; s < nSvc && uCount < 6; ++s) {
            const auto u = dev.getServiceUUID(s);
            if (u.bitSize() == 16) uuids[uCount++] = static_cast<uint16_t>(u.getNative()->u16.value);
        }
        sig.svcUuids16 = uuids;
        sig.svcUuidCount = uCount;
        dst.svcCount = static_cast<uint8_t>(nSvc > 255 ? 255 : nSvc);
        if (dev.haveAppearance()) sig.appearance = dev.getAppearance();

        const auto id = classifier::classify(sig);
        dst.kind = id.kind;
        dst.confidence = id.confidence;
        snprintf(dst.modelHint, sizeof(dst.modelHint), "%s", id.modelHint);
        snprintf(dst.reason, sizeof(dst.reason), "%s", id.reason);

        if (dst.named) {
            snprintf(dst.name, sizeof(dst.name), "%s", advName.c_str());
        } else if (id.modelHint[0] && id.confidence >= 36) {
            snprintf(dst.name, sizeof(dst.name), "%s", id.modelHint);
        } else {
            char macBuf[18];
            lan::formatMac(macBuf, dst.mac);
            snprintf(dst.name, sizeof(dst.name), "%s", macBuf);
        }
        ++count_;
    }

    // Sort strongest RSSI first.
    for (uint16_t i = 1; i < count_; ++i) {
        const BleItem key = items_[i];
        int16_t j = static_cast<int16_t>(i) - 1;
        while (j >= 0 && items_[j].rssi < key.rssi) {
            items_[j + 1] = items_[j];
            --j;
        }
        items_[j + 1] = key;
    }
    scan->clearResults();
    list_.selected = 0;
    list_.scrollOffset = 0;
    list_.configure(count_, 5);
    scanning_ = false;
}

void BleScanModule::launchFinder(AppContext& ctx) const {
    if (list_.selected >= count_) return;
    const auto& dev = items_[list_.selected];
    auto& t = FinderBridge::pending();
    t = FinderTarget{};
    t.valid = true;
    t.source = FinderSource::Ble;
    memcpy(t.mac, dev.mac, 6);
    t.randomMac = (dev.addrType != 0);
    t.initialRssi = dev.rssi;
    t.kind = dev.kind;
    t.confidence = dev.confidence;
    snprintf(t.name, sizeof(t.name), "%s", dev.name);
    snprintf(t.modelHint, sizeof(t.modelHint), "%s", dev.modelHint);
    snprintf(t.reason, sizeof(t.reason), "%s", dev.reason);
    ctx.openModule("ble.radar");
}

void BleScanModule::onTick(AppContext& ctx, uint32_t nowMs) {
    if (!scanning_) return;
    auto* scan = NimBLEDevice::getScan();
    if (!scan->isScanning() || (nowMs - scanStartMs_) > 4200u) {
        scan->stop();
        collectResults();
        ctx.requestDirty(Dirty::All);
        return;
    }
    const uint8_t elapsedSec = static_cast<uint8_t>((nowMs - scanStartMs_) / 1000u);
    if (elapsedSec != lastElapsedSec_) {
        lastElapsedSec_ = elapsedSec;
        ctx.requestDirty(Dirty::Content);
    }
}

ModuleResult BleScanModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (ev.isBack()) {
        if (detailView_) {
            detailView_ = false;
            ctx.requestDirty(Dirty::Content | Dirty::Footer | Dirty::StatusBar);
            return ModuleResult::Stay;
        }
        return ModuleResult::Exit;
    }
    if (!ev.isPressOrRepeat()) return ModuleResult::Stay;

    if (ev.code == KeyCode::Tab) {
        if (!scanning_) startScan(ctx);
        return ModuleResult::Stay;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 'f' || ev.ch == 'F') && count_ > 0 && !scanning_) {
        launchFinder(ctx);
        return ModuleResult::Stay;
    }

    if (detailView_) {
        if (ev.code == KeyCode::Left || ev.code == KeyCode::Up) {
            if (list_.move(-1, true)) ctx.requestDirty(Dirty::Content);
        } else if (ev.code == KeyCode::Right || ev.code == KeyCode::Down) {
            if (list_.move(1, true)) ctx.requestDirty(Dirty::Content);
        }
        return ModuleResult::Stay;
    }

    if (ev.code == KeyCode::Left || ev.code == KeyCode::Up) {
        if (list_.move(-1, true)) ctx.requestDirty(Dirty::Content);
    } else if (ev.code == KeyCode::Right || ev.code == KeyCode::Down) {
        if (list_.move(1, true)) ctx.requestDirty(Dirty::Content);
    } else if (ev.code == KeyCode::Enter || ev.code == KeyCode::Space) {
        if (count_ > 0) {
            detailView_ = true;
            ctx.requestDirty(Dirty::Content | Dirty::Footer | Dirty::StatusBar);
        } else if (!scanning_) {
            startScan(ctx);
        }
    }
    return ModuleResult::Stay;
}

void BleScanModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);

    if (scanning_) {
        char sub[28];
        snprintf(sub, sizeof(sub), "Fingerprinting · %us", static_cast<unsigned>(lastElapsedSec_));
        ui::drawEmptyState(p, t, "Scanning BLE...", sub, true, Category::Ble);
        return;
    }

    if (detailView_ && list_.selected < count_) {
        const auto& dev = items_[list_.selected];
        const ui::Rect card{6, ui::Layout::kContentY + 4, ui::Layout::kW - 12, 98};
        ui::drawCard(p, t, card, false, 8);

        const char* typeBadge = classifier::kindBadge(dev.kind);
        const int16_t badgeW = static_cast<int16_t>(p.textWidth(typeBadge, ui::FontRole::Micro) + 14);
        ui::drawBadge(p, t, card.right() - 8, card.y + 12, typeBadge, t.accentBright, t.accentSoft);
        p.drawTextEllipsized(dev.name, card.x + 10, card.y + 12,
                             static_cast<int16_t>(card.w - 24 - badgeW), t.textPrimary, ui::FontRole::Title);
        p.drawHLine(card.x + 10, card.y + 24, card.w - 20, t.divider);

        char guessBuf[32];
        snprintf(guessBuf, sizeof(guessBuf), "%s (%u%%)", dev.modelHint, static_cast<unsigned>(dev.confidence));
        ui::drawKeyValueRow(p, t, card.x + 10, card.y + 36, card.w - 20, "Guess", guessBuf, t.accentBright);
        ui::drawKeyValueRow(p, t, card.x + 10, card.y + 50, card.w - 20, "Why", dev.reason, t.textPrimary);

        char macBuf[18];
        lan::formatMac(macBuf, dev.mac);
        ui::drawKeyValueRow(p, t, card.x + 10, card.y + 64, card.w - 20, "MAC", macBuf,
                            dev.addrType == 0 ? t.textSecondary : t.warn);

        char sigBuf[34];
        snprintf(sigBuf, sizeof(sigBuf), "%d dBm · %s · Mfg 0x%04X",
                 static_cast<int>(dev.rssi), dev.addrType == 0 ? "PUB" : "RND",
                 static_cast<unsigned>(dev.mfgId));
        ui::drawKeyValueRow(p, t, card.x + 10, card.y + 78, card.w - 20, "RF", sigBuf, t.textSecondary);

        char extra[32];
        snprintf(extra, sizeof(extra), "Services: %u  (F to locate)", static_cast<unsigned>(dev.svcCount));
        p.drawTextEllipsized(extra, card.x + 10, card.y + 91, card.w - 20, t.textDim, ui::FontRole::Micro);
        return;
    }

    if (count_ == 0) {
        ui::drawEmptyState(p, t, "No BLE devices", "Enter or Tab to rescan", true, Category::Ble);
        return;
    }

    const int16_t startY = ui::Layout::kContentY + 3;
    const int16_t rowH = 19;
    const int16_t gap = 1;
    const bool showScroll = count_ > list_.visibleRows;
    const int16_t rowW = static_cast<int16_t>(ui::Layout::kW - (showScroll ? 16 : 12));

    for (uint16_t v = 0; v < list_.visibleRows; ++v) {
        const uint16_t idx = static_cast<uint16_t>(list_.scrollOffset + v);
        if (idx >= count_) break;
        const auto& dev = items_[idx];
        const bool sel = (idx == list_.selected);
        const bool inv = sel && t.invertSelected;
        const ui::Rect r{6, static_cast<int16_t>(startY + v * (rowH + gap)), rowW, rowH};
        const int16_t cy = r.midY();

        if (sel) {
            p.fillRoundRect(r, 5, inv ? t.accent : t.surfaceAlt);
            if (!inv) {
                p.fillRoundRect(static_cast<int16_t>(r.x + 1), static_cast<int16_t>(r.y + 4),
                                2, static_cast<int16_t>(r.h - 8), 1, t.accentBright);
            }
        }

        ui::drawSignalBars(p, t, static_cast<int16_t>(r.x + 8), static_cast<int16_t>(cy + 4),
                           dev.rssi, sel && !inv);

        char rssiBuf[8];
        snprintf(rssiBuf, sizeof(rssiBuf), "%d", static_cast<int>(dev.rssi));
        const int16_t rssiRight = static_cast<int16_t>(r.right() - 6);
        p.drawTextMidRight(rssiBuf, rssiRight, cy,
                           inv ? t.onAccent : (sel ? t.accentBright : t.textDim), ui::FontRole::Mono);

        const char* badge = classifier::kindBadge(dev.kind);
        const int16_t badgeRight = static_cast<int16_t>(rssiRight - p.textWidth(rssiBuf, ui::FontRole::Mono) - 7);
        p.drawTextMidRight(badge, badgeRight, cy,
                           inv ? t.onAccent : (dev.kind != DeviceKind::Unknown ? t.accentBright : t.textDim),
                           ui::FontRole::Micro);

        const int16_t textRight = static_cast<int16_t>(badgeRight - p.textWidth(badge, ui::FontRole::Micro) - 6);
        const int16_t textX = static_cast<int16_t>(r.x + 25);
        p.drawTextEllipsized(dev.name, textX, cy, static_cast<int16_t>(textRight - textX),
                             inv ? t.onAccent : (sel ? t.textPrimary : t.textSecondary),
                             (dev.named || dev.confidence >= 40)
                                 ? (sel ? ui::FontRole::Title : ui::FontRole::Body)
                                 : ui::FontRole::Mono);
    }

    if (showScroll) {
        ui::drawScrollbar(p, t, ui::Layout::kW - 6, static_cast<int16_t>(startY + 2), 95,
                          list_.count, list_.visibleRows, list_.scrollOffset);
    }
}

void BleScanModule::onExit(AppContext& ctx) {
    (void)ctx;
    if (auto* scan = NimBLEDevice::getScan()) {
        scan->stop();
        scan->clearResults();
    }
    NimBLEDevice::deinit(true);
}

const ui::KeyHint* BleScanModule::footerHints(size_t& outCount) const {
    if (detailView_) {
        static constexpr ui::KeyHint kDetail[] = {{"F", "Find"}, {"Tab", "Scan"}, {"Esc", "List"}};
        outCount = 3;
        return kDetail;
    }
    static constexpr ui::KeyHint kList[] = {{"F", "Find"}, {"Ent", "Info"}, {"Tab", "Scan"}};
    outCount = 3;
    return kList;
}

} // namespace krax
