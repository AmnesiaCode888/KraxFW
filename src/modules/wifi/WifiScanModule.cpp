#include "WifiScanModule.hpp"
#include "core/FinderModel.hpp"
#include "core/LanModel.hpp"
#include <WiFi.h>
#include <cstdio>
#include <cstring>
#include <esp_wifi.h>

namespace krax {

namespace {
const char* authLabel(uint8_t mode) {
    switch (mode) {
        case WIFI_AUTH_OPEN:            return "Open";
        case WIFI_AUTH_WEP:             return "WEP";
        case WIFI_AUTH_WPA_PSK:         return "WPA";
        case WIFI_AUTH_WPA2_PSK:        return "WPA2";
        case WIFI_AUTH_WPA_WPA2_PSK:    return "WPA/2";
        case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2 Ent";
        case WIFI_AUTH_WPA3_PSK:        return "WPA3";
        case WIFI_AUTH_WPA2_WPA3_PSK:   return "WPA2/3";
        default:                        return "Other";
    }
}
} // namespace

void WifiScanModule::collect(AppContext& ctx, int n) {
    uint8_t previous[6]{};
    const bool hadSelection = list_.count > 0;
    if (hadSelection) memcpy(previous, items_[list_.selected].bssid, 6);

    int count = 0;
    for (int i = 0; i < n; ++i) {
        const auto* ap = scanRecord(i);
        if (!ap) continue;
        if (count == kMaxNets && ap->rssi <= items_[kMaxNets - 1].rssi) continue;

        NetItem item{};
        memcpy(item.ssid, ap->ssid, sizeof(item.ssid) - 1);
        memcpy(item.bssid, ap->bssid, 6);
        item.rssi = ap->rssi;
        item.channel = ap->primary;
        item.auth = ap->authmode;

        DeviceSignals sig{};
        memcpy(sig.mac, ap->bssid, 6);
        sig.macValid = true;
        sig.name = item.ssid[0] ? item.ssid : nullptr;
        sig.isAp = true;
        sig.hidden = (item.ssid[0] == 0);
        const auto id = classifier::classify(sig);
        item.kind = id.kind;
        item.confidence = id.confidence;
        snprintf(item.modelHint, sizeof(item.modelHint), "%s", id.modelHint);
        snprintf(item.reason, sizeof(item.reason), "%s", id.reason);

        int j = (count < kMaxNets) ? count++ : (kMaxNets - 1);
        while (j > 0 && items_[j - 1].rssi < item.rssi) {
            items_[j] = items_[j - 1];
            --j;
        }
        items_[j] = item;
    }

    bool restored = false;
    for (int i = 0; hadSelection && i < count; ++i) {
        if (memcmp(previous, items_[i].bssid, 6) != 0) continue;
        list_.selected = i;
        restored = true;
        break;
    }
    if (!restored && detail_) {
        detail_ = false;
        ctx.showToastTone("Network no longer in list", ToastTone::Warn);
    }
    list_.configure(count, 5);
}

void WifiScanModule::launchFinder(AppContext& ctx) const {
    if (!list_.count) return;
    const auto& net = items_[list_.selected];
    auto& t = FinderBridge::pending();
    t = FinderTarget{};
    t.valid = true;
    t.source = FinderSource::WifiAp;
    memcpy(t.mac, net.bssid, 6);
    t.channel = net.channel;
    t.randomMac = classifier::isLocallyAdministeredMac(net.bssid);
    t.initialRssi = net.rssi;
    t.kind = net.kind;
    t.confidence = net.confidence;
    snprintf(t.name, sizeof(t.name), "%s", net.ssid[0] ? net.ssid : "Hidden AP");
    snprintf(t.modelHint, sizeof(t.modelHint), "%s", net.modelHint);
    snprintf(t.reason, sizeof(t.reason), "%s", net.reason);
    ctx.openModule("wifi.finder");
}

void WifiScanModule::launchDeauth(AppContext& ctx) const {
    if (!list_.count) return;
    const auto& net = items_[list_.selected];
    auto& t = FinderBridge::pending();
    t = FinderTarget{};
    t.valid = true;
    t.source = FinderSource::WifiAttack;
    memcpy(t.mac, net.bssid, 6);
    t.channel = net.channel;
    t.initialRssi = net.rssi;
    snprintf(t.name, sizeof(t.name), "%s", net.ssid[0] ? net.ssid : "Hidden AP");
    ctx.openModule("wifi.deauth");
}

void WifiScanModule::launchConnect(AppContext& ctx) const {
    if (!list_.count) return;
    const auto& net = items_[list_.selected];
    if (!net.ssid[0]) {
        ctx.showToastTone("Hidden SSID unsupported", ToastTone::Warn);
        return;
    }
    auto& intent = WifiConnectIntent::pending();
    intent = WifiConnectIntent{};
    intent.valid = true;
    snprintf(intent.ssid, sizeof(intent.ssid), "%s", net.ssid);
    intent.auth = net.auth;
    intent.channel = net.channel;
    memcpy(intent.bssid, net.bssid, 6);
    ctx.openModule("wifi.lan");
}

bool WifiScanModule::statusContext(const AppContext& ctx, char* out, size_t len, uint16_t& color) const {
    if (busy_ || failed_ || total_ <= list_.count) return WifiSurvey::statusContext(ctx, out, len, color);
    color = ctx.getTheme(ctx.config).accentBright;
    snprintf(out, len, "%u/%u", static_cast<unsigned>(list_.count), static_cast<unsigned>(total_));
    return true;
}

ModuleResult WifiScanModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (busy_ && !ev.isBack()) return ModuleResult::Stay;
    if (ev.isBack()) {
        if (!detail_ || busy_) return ModuleResult::Exit;
        detail_ = false;
        ctx.requestDirty(Dirty::All);
    } else if (ev.type == KeyEventType::Press && (ev.code == KeyCode::Tab || (!list_.count && ev.isSelect()))) {
        refresh(ctx);
    } else if (ev.type == KeyEventType::Press && ev.code == KeyCode::Char &&
               (ev.ch == 'f' || ev.ch == 'F') && list_.count) {
        launchFinder(ctx);
    } else if (ev.type == KeyEventType::Press && ev.code == KeyCode::Char &&
               (ev.ch == 'c' || ev.ch == 'C') && list_.count) {
        launchConnect(ctx);
    } else if (ev.type == KeyEventType::Press && ev.code == KeyCode::Char &&
               (ev.ch == 'd' || ev.ch == 'D') && list_.count) {
        launchDeauth(ctx);
    } else if (ev.type == KeyEventType::Press && ev.isSelect() && list_.count) {
        detail_ = !detail_;
        ctx.requestDirty(Dirty::All);
    } else if (ev.isLeft() || ev.isUp() || ev.isRight() || ev.isDown()) {
        if (list_.move(ev.isLeft() || ev.isUp() ? -1 : 1)) ctx.requestDirty(Dirty::Content);
    }
    return ModuleResult::Stay;
}

void WifiScanModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    using ui::FontRole;
    const auto& t = ctx.getTheme(ctx.config);
    if (busy_ || !list_.count) return empty(p, t);

    char buf[34];
    if (detail_) {
        const auto& net = items_[list_.selected];
        const int16_t topY = static_cast<int16_t>(ui::Layout::kContentY + 4);

        const ui::Rect heroCard{6, topY, ui::Layout::kW - 12, 42};
        if (p.intersects(heroCard.y, heroCard.h)) {
            ui::drawCard(p, t, heroCard);
            ui::drawDeviceKindIcon(p, net.kind, static_cast<int16_t>(heroCard.x + 14),
                                   static_cast<int16_t>(heroCard.y + 13), t.accentBright);
            p.drawTextEllipsized(net.ssid[0] ? net.ssid : "Hidden network",
                                 static_cast<int16_t>(heroCard.x + 26),
                                 static_cast<int16_t>(heroCard.y + 13),
                                 132, t.textPrimary, FontRole::Title);
            ui::drawBadge(p, t, static_cast<int16_t>(heroCard.right() - 10),
                          static_cast<int16_t>(heroCard.y + 13),
                          classifier::kindBadge(net.kind), t.accentBright, t.accentSoft);

            ui::drawSignalBars(p, t, static_cast<int16_t>(heroCard.x + 10),
                               static_cast<int16_t>(heroCard.y + 34), net.rssi, true, false);
            snprintf(buf, sizeof(buf), "%d dBm", net.rssi);
            p.drawTextMidLeft(buf, static_cast<int16_t>(heroCard.x + 26),
                              static_cast<int16_t>(heroCard.y + 31), t.accentBright, FontRole::Mono);
            snprintf(buf, sizeof(buf), "Ch %u · %s", static_cast<unsigned>(net.channel), authLabel(net.auth));
            p.drawTextMidRight(buf, static_cast<int16_t>(heroCard.right() - 10),
                               static_cast<int16_t>(heroCard.y + 31), t.textSecondary, FontRole::Micro);
        }

        const ui::Rect infoCard{6, static_cast<int16_t>(topY + 47), ui::Layout::kW - 12, 49};
        if (p.intersects(infoCard.y, infoCard.h)) {
            ui::drawCard(p, t, infoCard);
            const int16_t x = static_cast<int16_t>(infoCard.x + 10);
            const int16_t w = static_cast<int16_t>(infoCard.w - 20);
            snprintf(buf, sizeof(buf), "%s (%u%%)", net.modelHint, static_cast<unsigned>(net.confidence));
            ui::drawKeyValueRow(p, t, x, static_cast<int16_t>(infoCard.y + 11), w,
                                "Guess", buf, t.accentBright);
            ui::drawKeyValueRow(p, t, x, static_cast<int16_t>(infoCard.y + 25), w,
                                "Why", net.reason, t.textPrimary);
            char mac[18];
            wifi::formatMac(mac, net.bssid);
            ui::drawKeyValueRow(p, t, x, static_cast<int16_t>(infoCard.y + 39), w,
                                "BSSID", mac, t.textSecondary);
        }
        return;
    }

    const bool scroll = list_.count > list_.visibleRows;
    for (uint16_t v = 0; v < list_.visibleRows; ++v) {
        const int idx = list_.scrollOffset + v;
        if (idx >= list_.count) break;
        const int y = 29 + v * 20;
        if (!p.intersects(y - 9, 18)) continue;
        const auto& net = items_[idx];
        const bool selected = idx == list_.selected;
        const auto ink = selected ? t.onAccent : t.textPrimary;
        p.fillRoundRect(6, y - 9, scroll ? 224 : 228, 18, 6, selected ? t.accent : t.surface);

        ui::drawSignalBars(p, t, 11, static_cast<int16_t>(y + 4), net.rssi, true, selected);
        const bool open = net.auth == WIFI_AUTH_OPEN;
        const char* tag = open ? "OPEN" : classifier::kindBadge(net.kind);
        p.drawTextEllipsized(net.ssid[0] ? net.ssid : "Hidden network", 33, y, 114,
                             ink, selected ? FontRole::Title : FontRole::Body);
        p.drawTextMidRight(tag, 184, y, selected ? ink : (open ? t.warn : t.textDim), FontRole::Micro);
        snprintf(buf, sizeof(buf), "%d", net.rssi);
        p.drawTextMidRight(buf, 222, y, selected ? ink : t.textSecondary, FontRole::Mono);
    }
    if (scroll) ui::drawScrollbar(p, t, 233, 21, 95, list_.count, list_.visibleRows, list_.scrollOffset);
}

const ui::KeyHint* WifiScanModule::footerHints(size_t& count) const {
    if (busy_ || !list_.count) return emptyHints(count);
    static constexpr ui::KeyHint details[] = {{"F", "Find"}, {"D", "Deauth"}, {"C", "Join"}, {"Esc", "List"}};
    static constexpr ui::KeyHint rows[] = {{"Ent", "Info"}, {"Tab", "Scan"}, {"Esc", "Back"}};
    count = detail_ ? 4 : 3;
    return detail_ ? details : rows;
}

} // namespace krax
