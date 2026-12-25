#include "WifiLanModule.hpp"
#include "ui/Layout.hpp"
#include <Arduino.h>
#include <WiFi.h>
#include <cstdio>

namespace krax {

void WifiLanModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);

    if (view_ == View::Connecting) {
        ui::drawConnectScene(p, t, ui::ConnectScene::WifiJoin,
                             "Connecting WiFi...", nullptr, targetSsid_, animPhase_);
        return;
    }

    if (view_ == View::Password) {
        const ui::Rect card{6, 21, 228, 96};
        ui::drawCard(p, t, card);
        p.drawTextEllipsized(targetSsid_, card.x + 11, card.y + 16, card.w - 22, t.textPrimary, ui::FontRole::Title);
        p.drawTextMidLeft("WiFi password", card.x + 11, card.y + 32, t.textSecondary, ui::FontRole::Micro);

        p.fillRoundRect(card.x + 10, card.y + 42, card.w - 20, 22, 5, t.bg);
        char shown[68];
        if (showPass_) {
            snprintf(shown, sizeof(shown), "%s_", passInput_.c_str());
        } else {
            uint8_t k = 0;
            const uint8_t len = passInput_.length();
            for (; k < len && k < 64; ++k) shown[k] = '*';
            shown[k++] = '_';
            shown[k] = '\0';
        }
        // Tail-clip long passwords so cursor is always visible
        const int16_t maxW = static_cast<int16_t>(card.w - 32);
        const char* ptr = shown;
        while (*ptr && p.textWidth(ptr, ui::FontRole::Mono) > maxW) ++ptr;
        p.drawTextMidLeft(ptr, card.x + 16, card.y + 53, t.accentBright, ui::FontRole::Mono);
        p.drawTextMidLeft(showPass_ ? "Tab: hide  Fn+`: cancel" : "Tab: show  Fn+`: cancel",
                          card.x + 11, card.y + 74, t.textDim, ui::FontRole::Micro);
        return;
    }

    if (view_ == View::PickAp) {
        if (apScanning_) {
            ui::drawConnectScene(p, t, ui::ConnectScene::WifiScan,
                                 "Scanning WiFi...", "Pick network to inspect LAN", nullptr, animPhase_);
            return;
        }
        if (apCount_ == 0) {
            ui::drawEmptyState(p, t, "No networks", "Tab to scan again", true, Category::WiFi);
            return;
        }
        const int16_t startY = ui::Layout::kPanel.y;
        const bool scroll = apCount_ > apList_.visibleRows;
        const int16_t rowW = static_cast<int16_t>(ui::Layout::kW - (scroll ? 16 : 12));
        for (uint16_t v = 0; v < apList_.visibleRows; ++v) {
            const uint16_t idx = static_cast<uint16_t>(apList_.scrollOffset + v);
            if (idx >= apCount_) break;
            const auto& ap = aps_[idx];
            const bool sel = (idx == apList_.selected);
            const ui::Rect r{6, static_cast<int16_t>(startY + v * 20), rowW, ui::Layout::kRowH};
            const char* tag = ap.saved ? "SAVED" : (ap.auth == WIFI_AUTH_OPEN ? "OPEN" : "WPA");
            ui::drawListRow(p, t, r, ap.ssid, tag,
                            ap.saved ? t.ok : (ap.auth == WIFI_AUTH_OPEN ? t.warn : t.textDim),
                            sel, false, 24, 4);
            ui::drawSignalBars(p, t, static_cast<int16_t>(r.x + 8), static_cast<int16_t>(r.midY() + 4),
                               ap.rssi, true, sel);
        }
        if (scroll) {
            ui::drawScrollbar(p, t, ui::Layout::kW - 6, startY + 2, 95,
                              apList_.count, apList_.visibleRows, apList_.scrollOffset, true);
        }
        return;
    }

    if (view_ == View::LanDetail && hostList_.selected < hostCount_) {
        const auto& h = hosts_[hostList_.selected];
        const char* badge = classifier::kindBadge(h.kind);
        const int16_t bw = static_cast<int16_t>(p.textWidth(badge, ui::FontRole::Micro) + 14);
        ui::drawDeviceKindIcon(p, h.kind, 16, 29, t.accentBright);
        ui::drawBadge(p, t, 228, 29, badge, t.accentBright, t.accentSoft);
        p.drawTextEllipsized(h.name, 28, 29, static_cast<int16_t>(200 - bw), t.textPrimary, ui::FontRole::Title);
        p.drawHLine(10, 41, 220, t.divider);

        char ipBuf[16];
        char macBuf[18];
        char guessBuf[34];
        char portsBuf[32];
        char mdnsBuf[32];
        lan::formatIp(ipBuf, h.ip);
        lan::formatMac(macBuf, h.mac);
        snprintf(guessBuf, sizeof(guessBuf), "%s (%u%%)", h.modelHint, static_cast<unsigned>(h.confidence));
        classifier::formatPortMask(h.portMask, portsBuf, sizeof(portsBuf));
        classifier::formatMdnsMask(h.mdnsMask, mdnsBuf, sizeof(mdnsBuf));

        ui::drawKeyValueRow(p, t, 12, 52, 216, "Guess", guessBuf, t.accentBright);
        ui::drawKeyValueRow(p, t, 12, 67, 216, "Why", h.reason, t.textPrimary);
        ui::drawKeyValueRow(p, t, 12, 82, 216, "IP", ipBuf, t.textPrimary);
        ui::drawKeyValueRow(p, t, 12, 96, 216, "MAC",
                            lan::isZeroMac(h.mac) ? "Pending" : macBuf,
                            classifier::isLocallyAdministeredMac(h.mac) ? t.warn : t.textSecondary);
        char extra[72];
        snprintf(extra, sizeof(extra), "P:%s  S:%s", portsBuf, mdnsBuf);
        p.drawTextEllipsized(extra, 12, 111, 216, t.textDim, ui::FontRole::Micro);
        return;
    }

    const bool scanningLan = (stage_ != ScanStage::Idle && stage_ != ScanStage::Done);
    const uint8_t stageIdx = stage_ == ScanStage::ArpSweep ? 0
                           : stage_ == ScanStage::MdnsQuery ? 1
                           : stage_ == ScanStage::SsdpListen ? 2
                           : stage_ == ScanStage::PortProbe ? 3 : 4;

    if (hostCount_ == 0) {
        ui::drawStagePipeline(p, t, 27, stageIdx, false);
        const uint8_t ph = static_cast<uint8_t>((millis() / 200u) % 4u);
        p.drawCircle(120, 62, static_cast<int16_t>(14 + ph * 3), t.accentBright);
        p.fillCircle(120, 62, 11, t.accentSoft);
        ui::drawCategoryIcon(p, Category::WiFi, 120, 62, t.accentBright, 1);
        p.drawTextMidCentered("Scanning LAN...", 120, 88, t.textPrimary, ui::FontRole::Title);
        p.drawTextMidCentered(targetSsid_, 120, 103, t.textSecondary, ui::FontRole::Micro);
        return;
    }

    int16_t startY = ui::Layout::kPanel.y;
    uint16_t visRows = hostList_.visibleRows;
    uint16_t scrollOff = hostList_.scrollOffset;
    if (scanningLan) {
        ui::drawStagePipeline(p, t, 25, stageIdx, false);
        startY = 36;
        visRows = 4;
        if (hostList_.selected >= scrollOff + visRows) {
            scrollOff = static_cast<uint16_t>(hostList_.selected - visRows + 1);
        } else if (hostList_.selected < scrollOff) {
            scrollOff = hostList_.selected;
        }
    }
    const bool scroll = hostCount_ > visRows;
    const int16_t rowW = static_cast<int16_t>(ui::Layout::kW - (scroll ? 16 : 12));
    for (uint16_t v = 0; v < visRows; ++v) {
        const uint16_t idx = static_cast<uint16_t>(scrollOff + v);
        if (idx >= hostCount_) break;
        const auto& h = hosts_[idx];
        const bool sel = (idx == hostList_.selected);
        const ui::Rect r{6, static_cast<int16_t>(startY + v * 20), rowW, ui::Layout::kRowH};
        const char* display = h.modelHint[0] && h.kind != DeviceKind::Unknown ? h.modelHint : h.name;
        ui::drawListRow(p, t, r, display, classifier::kindBadge(h.kind),
                        h.isGateway ? t.ok : t.textDim,
                        sel, false, 24, 4);
        ui::drawDeviceKindIcon(p, h.kind, static_cast<int16_t>(r.x + 13), r.midY(),
                               sel ? t.onAccent : (h.isGateway ? t.ok : t.accentBright));
    }
    if (scroll) {
        ui::drawScrollbar(p, t, ui::Layout::kW - 6, static_cast<int16_t>(startY + 2),
                          static_cast<int16_t>(visRows * 20 - 5),
                          hostList_.count, visRows, scrollOff, true);
    }
}

const ui::KeyHint* WifiLanModule::footerHints(size_t& outCount) const {
    if (view_ == View::Connecting || (view_ == View::PickAp && apScanning_)) {
        static constexpr ui::KeyHint cancel[] = {{"Esc", "Cancel"}};
        outCount = 1;
        return cancel;
    }
    if (view_ == View::Password) {
        static constexpr ui::KeyHint kPwHide[] = {{"Ent", "Join"}, {"Tab", "Hide"}, {"Fn+`", "Cancel"}};
        static constexpr ui::KeyHint kPwShow[] = {{"Ent", "Join"}, {"Tab", "Show"}, {"Fn+`", "Cancel"}};
        outCount = 3;
        return showPass_ ? kPwHide : kPwShow;
    }
    if (view_ == View::PickAp) {
        static constexpr ui::KeyHint kAp[] = {{"Ent", "Join"}, {"X", "Forget"}, {"Tab", "Scan"}};
        outCount = 3;
        return kAp;
    }
    if (view_ == View::LanDetail) {
        static constexpr ui::KeyHint kDet[] = {{"F", "Find"}, {"W", "Wake"}, {"← →", "Next"}, {"Esc", "List"}};
        outCount = 4;
        return kDet;
    }
    static constexpr ui::KeyHint kLan[] = {{"Ent", "Info"}, {"F", "Find"}, {"W", "Wake"}, {"Esc", "Back"}};
    outCount = 4;
    return kLan;
}

} // namespace krax
