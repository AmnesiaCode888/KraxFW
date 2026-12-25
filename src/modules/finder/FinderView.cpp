#include "FinderModule.hpp"
#include "core/DeviceClassifier.hpp"
#include "core/LanModel.hpp"
#include "ui/Layout.hpp"
#include "ui/SignalMapView.hpp"
#include <cstdio>

namespace krax {

void FinderModule::renderRadar(const ui::Theme& t, ui::BandPainter& p,
                               const ui::Rect& card, uint32_t now) const {
    const bool ble = target_.source == FinderSource::Ble;
    if (!blipCount_) {
        ui::drawConnectScene(p, t, ble ? ui::ConnectScene::BleScan : ui::ConnectScene::WifiScan,
                             ble ? "Scanning BLE..." : "Scanning WiFi...", "Tab · Switch radio",
                             nullptr, (sweepAngle_ / 30u) % 12u);
        return;
    }
    // A card carousel avoids implying a bearing from a device address.
    const auto& item = blips_[blipSel_];
    const bool stale = now - item.lastSeenMs > FinderTracker::kStaleMs;
    ui::drawCard(p, t, card);
    p.fillRoundRect(14, 28, 54, 57, 6, t.accentSoft);
    ui::drawCategoryIcon(p, ble ? Category::Ble : Category::WiFi, 41, 52, t.accentBright, 2);
    char idx[16];
    snprintf(idx, sizeof(idx), "%u / %u", blipSel_ + 1, blipCount_);
    p.drawTextMidCentered(idx, 41, 75, t.textPrimary, ui::FontRole::Mono);
    p.drawTextEllipsized(item.name[0] ? item.name : "Unnamed", 78, 37, 146,
                         t.textPrimary, ui::FontRole::Title);
    char level[20];
    if (stale) snprintf(level, sizeof(level), "Last seen");
    else snprintf(level, sizeof(level), "%d dBm", item.rssi);
    p.drawTextMidLeft(level, 78, 56, stale ? t.warn : t.accentBright, ui::FontRole::Mono);
    ui::drawBadge(p, t, 225, 56, ble ? "BLE" : "WiFi", t.textSecondary, t.surfaceHi);
    ui::drawProgressBar(p, t, {78, 70, 147, 6}, stale ? 0 : FinderTracker::rssiToPct(item.rssi),
                        t.accentBright);
    p.drawHLine(15, 91, 210, t.divider);
    p.drawTextMidLeft("Tab  WiFi / BLE", 15, 104, t.textSecondary, ui::FontRole::Micro);
    p.drawTextMidRight("G  Map after lock", 225, 104, t.textSecondary, ui::FontRole::Micro);
}

void FinderModule::renderGuide(const ui::Theme& t, ui::BandPainter& p,
                               const ui::Rect& card, uint32_t now) const {
    const bool stale = tracker_.isStale(now);
    const ProximityZone z = FinderTracker::zoneFor(tracker_.smoothed(), stale);
    const SignalTrend tr = tracker_.trend(now);
    const int8_t delta = tracker_.trendDelta();
    const uint8_t pct = stale ? 0 : FinderTracker::rssiToPct(tracker_.smoothed());
    const uint16_t zoneCol = z == ProximityZone::Near ? t.ok
                           : z == ProximityZone::Hot  ? t.accentBright
                           : z == ProximityZone::Warm ? t.warn
                                                      : t.textDim;

    // Header row: Device icon + Name + Sound pill
    ui::drawDeviceKindIcon(p, target_.kind, static_cast<int16_t>(card.x + 12), static_cast<int16_t>(card.y + 10),
                           t.accentBright);
    ui::drawBadge(p, t, static_cast<int16_t>(card.right() - 6), static_cast<int16_t>(card.y + 10),
                  soundOn_ ? "SND" : "MUTE",
                  soundOn_ ? t.ok : t.textDim, t.surface);
    p.drawTextEllipsized(target_.name, static_cast<int16_t>(card.x + 24), static_cast<int16_t>(card.y + 10),
                         static_cast<int16_t>(card.w - 72), t.textPrimary, ui::FontRole::Title);

    // Left directional guidance box (elevated surface directly on open canvas)
    const ui::Rect dirBox{static_cast<int16_t>(card.x + 6), static_cast<int16_t>(card.y + 22), 62, 60};
    p.fillRoundRect(dirBox, 6, t.surface);
    const uint16_t dirCol = tr == SignalTrend::Here    ? t.ok
                          : tr == SignalTrend::Closer  ? t.ok
                          : tr == SignalTrend::Farther ? t.danger
                          : tr == SignalTrend::Hold    ? t.accentBright
                                                       : t.textDim;
    const int16_t dx = dirBox.midX();
    if (tr == SignalTrend::Closer) {
        p.fillTriangle(dx, dirBox.y + 9, dx - 12, dirBox.y + 25, dx + 12, dirBox.y + 25, dirCol);
    } else if (tr == SignalTrend::Farther) {
        p.fillTriangle(dx, dirBox.y + 25, dx - 12, dirBox.y + 9, dx + 12, dirBox.y + 9, dirCol);
    } else if (tr == SignalTrend::Here) {
        p.fillCircle(dx, dirBox.y + 17, 9, dirCol);
    } else {
        p.drawHLine(dx - 10, dirBox.y + 17, 20, dirCol);
        p.fillTriangle(dx + 12, dirBox.y + 17, dx + 6, dirBox.y + 12, dx + 6, dirBox.y + 22, dirCol);
        p.fillTriangle(dx - 12, dirBox.y + 17, dx - 6, dirBox.y + 12, dx - 6, dirBox.y + 22, dirCol);
    }
    const char* trend = stale ? "Waiting" : tr == SignalTrend::Here ? "Strong" :
                        tr == SignalTrend::Closer ? "Stronger" :
                        tr == SignalTrend::Farther ? "Weaker" : "Steady";
    p.drawTextMidCentered(trend, dx, dirBox.y + 36, dirCol, ui::FontRole::Body);
    char dBuf[12];
    if (stale) snprintf(dBuf, sizeof(dBuf), "--");
    else if (delta > 0) snprintf(dBuf, sizeof(dBuf), "+%d dB", static_cast<int>(delta));
    else if (delta < 0) snprintf(dBuf, sizeof(dBuf), "%d dB", static_cast<int>(delta));
    else snprintf(dBuf, sizeof(dBuf), "0 dB");
    p.drawTextMidCentered(dBuf, dx, dirBox.y + 48, t.textSecondary, ui::FontRole::Micro);

    // Right readout: big RSSI + ~distance + bar + sparkline
    const int16_t rx = static_cast<int16_t>(dirBox.right() + 8);
    const int16_t rw = static_cast<int16_t>(card.right() - rx - 8);
    char rssiBuf[12];
    if (stale) snprintf(rssiBuf, sizeof(rssiBuf), "--");
    else snprintf(rssiBuf, sizeof(rssiBuf), "%d", static_cast<int>(tracker_.smoothed()));


    p.drawTextMidLeft(rssiBuf, rx, card.y + 36, zoneCol, ui::FontRole::Hero);
    const int16_t unitX = static_cast<int16_t>(rx + p.textWidth(rssiBuf, ui::FontRole::Hero) + 3);
    p.drawTextMidLeft("dBm", unitX, card.y + 40, t.textDim, ui::FontRole::Micro);
    if (!stale) {
        ui::drawBadge(p, t, card.right() - 8, card.y + 34, FinderTracker::zoneLabel(z), t.bg, zoneCol);
    }
    ui::drawProgressBar(p, t, {rx, static_cast<int16_t>(card.y + 49), rw, 6}, pct, zoneCol);

    // Mini sparkline inside right zone (elevated surface on open canvas)
    const int16_t gy = static_cast<int16_t>(card.y + 59);
    const int16_t gh = 23;
    p.fillRoundRect(rx, gy, rw, gh, 5, t.surface);
    const uint8_t hc = tracker_.historyCount();
    const int16_t stepX = (rw - 4) / FinderTracker::kHistoryLen;
    for (uint8_t i = 0; i < hc; ++i) {
        const int8_t sample = tracker_.historyAt(i);
        const int16_t bx = static_cast<int16_t>(rx + 2 + i * stepX);
        if (sample == FinderTracker::kNoSample) {
            p.fillRect(bx, static_cast<int16_t>(gy + gh - 4), 2, 2, t.textDim);
            continue;
        }
        const uint8_t hp = FinderTracker::rssiToPct(sample);
        int16_t bh = static_cast<int16_t>((static_cast<uint16_t>(hp) * (gh - 5)) / 100u);
        if (bh < 2) bh = 2;
        p.fillRect(bx, static_cast<int16_t>(gy + gh - 3 - bh),
                   static_cast<int16_t>(stepX > 2 ? stepX - 1 : 2), bh,
                   (i + 1 == hc) ? zoneCol : t.accent);
    }

    // Clear bottom footer line
    char foot[48];
    if (target_.source == FinderSource::WifiClient) {
        if (pingOnlyMode_) {
            snprintf(foot, sizeof(foot), "ARP:%s  TX:%lu  Relay:%lu  Vol %u%%",
                     lastPingOk_ ? "OK" : "MISS",
                     static_cast<unsigned long>(lastClientPkts_),
                     static_cast<unsigned long>(lastApRelay_),
                     static_cast<unsigned>(volumePct_));
        } else {
            snprintf(foot, sizeof(foot), "TX:%lu  Relay:%lu  Peak %d  Vol %u%%",
                     static_cast<unsigned long>(lastClientPkts_),
                     static_cast<unsigned long>(lastApRelay_),
                     tracker_.hasSample() ? static_cast<int>(tracker_.peak()) : 0,
                     static_cast<unsigned>(volumePct_));
        }
    } else {
        snprintf(foot, sizeof(foot), "%s · Peak %d dBm · R=List · Vol %u%%",
                 locked_ ? "LOCK" : "AUTO",
                 tracker_.hasSample() ? static_cast<int>(tracker_.peak()) : 0,
                 static_cast<unsigned>(volumePct_));
    }
    p.drawTextEllipsized(foot, card.x + 9, card.bottom() - 8, card.w - 18, t.textDim, ui::FontRole::Micro);
}

void FinderModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);
    const auto area = ui::Layout::kPanel;
    if (!p.intersects(area.y, area.h)) return;
    const uint32_t now = millis();

    if (mapOpen_) {
        ui::drawSignalMap(p, t, map_, target_.name,
                          (lastRenderMs_ / 260u) % 2u);
        return;
    }
    if (radarView_ && target_.source != FinderSource::WifiClient && !infoOpen_) {
        renderRadar(t, p, area, now);
        return;
    }

    if (!target_.valid) {
        const ui::ConnectScene sc = target_.source == FinderSource::Ble
            ? ui::ConnectScene::BleScan : ui::ConnectScene::WifiScan;
        const char* title = target_.source == FinderSource::Ble ? "Scanning BLE..." : "Scanning WiFi...";
        ui::drawConnectScene(p, t, sc, title, "R = List · Tab = BLE / WiFi", nullptr,
                             static_cast<uint8_t>((sweepAngle_ / 30u) % 12u));
        return;
    }

    if (infoOpen_) {
        char macBuf[18];
        lan::formatMac(macBuf, target_.mac);
        ui::drawDeviceKindIcon(p, target_.kind, 16, 29, t.accentBright);
        p.drawTextEllipsized(target_.name, 28, 29, 152, t.textPrimary, ui::FontRole::Title);
        ui::drawBadge(p, t, 228, 29, classifier::kindBadge(target_.kind),
                      t.accentBright, t.accentSoft);
        p.drawHLine(10, 41, 220, t.divider);

        char modelBuf[36];
        snprintf(modelBuf, sizeof(modelBuf), "%s (%u%%)", target_.modelHint, static_cast<unsigned>(target_.confidence));
        ui::drawKeyValueRow(p, t, 12, 53, 216, "Guess", modelBuf, t.accentBright);
        ui::drawKeyValueRow(p, t, 12, 68, 216, "Why", target_.reason, t.textPrimary);
        ui::drawKeyValueRow(p, t, 12, 83, 216, "MAC", macBuf,
                            target_.randomMac ? t.warn : t.textSecondary);
        if (target_.source == FinderSource::WifiClient) {
            char ipBuf[16];
            lan::formatIp(ipBuf, target_.ip);
            ui::drawKeyValueRow(p, t, 12, 98, 216, "IP", ipBuf, t.textPrimary);
        } else {
            char chBuf[24];
            snprintf(chBuf, sizeof(chBuf), "Ch %u  Vol %u%%", static_cast<unsigned>(target_.channel),
                     static_cast<unsigned>(volumePct_));
            ui::drawKeyValueRow(p, t, 12, 98, 216, "Link", chBuf, t.textSecondary);
        }
        return;
    }

    renderGuide(t, p, area, now);
}

const ui::KeyHint* FinderModule::footerHints(size_t& outCount) const {
    if (mapOpen_) {
        if (resetPending_) {
            static constexpr ui::KeyHint confirm[] = {{"Ent", "Clear grid?"}, {"Esc", "Cancel"}};
            outCount = 2;
            return confirm;
        }
        static constexpr ui::KeyHint mapHints[] = {{"↑↓←→", "Step"}, {"Ent", "New grid"}, {"Esc", "Guide"}};
        outCount = 3;
        return mapHints;
    }
    if (infoOpen_) {
        static constexpr ui::KeyHint kInfo[] = {{"I/Esc", "Guide"}, {"M", "Sound"}};
        outCount = 2;
        return kInfo;
    }
    if (radarView_ && target_.source != FinderSource::WifiClient) {
        static constexpr ui::KeyHint kRadar[] = {{"←→", "Pick"}, {"Ent", "Lock"}, {"Esc", "Back"}};
        outCount = 3;
        return kRadar;
    }
    if (target_.source == FinderSource::WifiClient) {
        static constexpr ui::KeyHint kLan[] = {{"M", "Sound"}, {"P", "Ping"}, {"I", "Info"}, {"Esc", "Back"}};
        outCount = 4;
        return kLan;
    }
    static constexpr ui::KeyHint locked[] = {{"G", "Map"}, {"M", "Sound"}, {"R", "List"}};
    static constexpr ui::KeyHint browse[] = {{"Ent", "Lock"}, {"M", "Sound"}, {"R", "List"}};
    outCount = 3;
    return locked_ ? locked : browse;
}

} // namespace krax
