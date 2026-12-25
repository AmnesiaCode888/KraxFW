#include "WifiSetupModule.hpp"
#include "services/ServiceHub.hpp"
#include "ui/Layout.hpp"
#include <Arduino.h>
#include <cstdio>
#include <cstring>

namespace krax {

const char* WifiSetupModule::screenTitle() const {
    if (view_ == View::Saved) return "Saved WiFi";
    if (view_ == View::Wps) return "WPS Connect";
    return "Internet";
}

void WifiSetupModule::onEnter(AppContext& ctx) {
    view_ = View::Menu;
    cursor_ = 0;
    savedCursor_ = 0;
    animPhase_ = 0;
    lastAnimMs_ = millis();
    if (ctx.services) {
        ctx.services->net.refreshSavedCount();
    }
    ctx.requestDirty(Dirty::StatusBar | Dirty::Content | Dirty::Footer);
}

void WifiSetupModule::onTick(AppContext& ctx, uint32_t nowMs) {
    if (!ctx.services) return;
    auto& net = ctx.services->net;

    if (view_ == View::Wps) {
        if ((nowMs - lastAnimMs_) >= 260u) {
            lastAnimMs_ = nowMs;
            animPhase_ = static_cast<uint8_t>((animPhase_ + 1u) % 4u);
            ctx.requestDirty(Dirty::Content);
        }
        if (net.state() == NetState::Connected) {
            ctx.showToastTone("WPS connected & saved!", ToastTone::Ok);
            view_ = View::Menu;
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content | Dirty::Footer);
        } else if (net.state() == NetState::WpsFailed) {
            ctx.showToastTone(net.statusText(), ToastTone::Warn);
            view_ = View::Menu;
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content | Dirty::Footer);
        }
    }
}

ModuleResult WifiSetupModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (!ctx.services) return ModuleResult::Exit;
    auto& net = ctx.services->net;

    if (view_ == View::Wps) {
        if (ev.isBack()) {
            net.cancelWps();
            view_ = View::Menu;
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content | Dirty::Footer);
        }
        return ModuleResult::Stay;
    }

    if (view_ == View::Saved) {
        if (ev.isBack()) {
            view_ = View::Menu;
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content | Dirty::Footer);
            return ModuleResult::Stay;
        }
        if (!ev.isPressOrRepeat()) return ModuleResult::Stay;
        const auto saved = net.loadSaved();
        if (saved.count == 0) return ModuleResult::Stay;
        if (savedCursor_ >= saved.count) savedCursor_ = static_cast<uint8_t>(saved.count - 1u);

        if (ev.isUp()) {
            savedCursor_ = savedCursor_ > 0 ? static_cast<uint8_t>(savedCursor_ - 1u)
                                            : static_cast<uint8_t>(saved.count - 1u);
            ctx.requestDirty(Dirty::Content);
        } else if (ev.isDown()) {
            savedCursor_ = static_cast<uint8_t>((savedCursor_ + 1u) % saved.count);
            ctx.requestDirty(Dirty::Content);
        } else if (ev.isSelect()) {
            if (net.connectSaved(savedCursor_)) {
                ctx.showToastTone("Connecting...", ToastTone::Info);
                view_ = View::Menu;
                ctx.requestDirty(Dirty::StatusBar | Dirty::Content | Dirty::Footer);
            } else {
                ctx.showToastTone(net.statusText()[0] ? net.statusText() : "Connect failed", ToastTone::Err);
                ctx.requestDirty(Dirty::Content);
            }
        } else if (ev.code == KeyCode::Char && (ev.ch == 'x' || ev.ch == 'X')) {
            char ssid[33]{};
            snprintf(ssid, sizeof(ssid), "%s", saved.entries[savedCursor_].ssid);
            if (net.forgetNetwork(ssid) == Error::None) {
                if (savedCursor_ > 0 && savedCursor_ >= net.savedCount()) --savedCursor_;
                ctx.showToastTone("Pair removed", ToastTone::Info);
                ctx.requestDirty(Dirty::Content);
            }
        }
        return ModuleResult::Stay;
    }

    // Main Internet menu
    if (ev.isBack()) return ModuleResult::Exit;
    if (!ev.isPressOrRepeat()) return ModuleResult::Stay;

    if (ev.isUp()) {
        cursor_ = cursor_ > 0 ? static_cast<uint8_t>(cursor_ - 1u)
                              : static_cast<uint8_t>(kMenuItems - 1u);
        ctx.requestDirty(Dirty::Content);
    } else if (ev.isDown()) {
        cursor_ = static_cast<uint8_t>((cursor_ + 1u) % kMenuItems);
        ctx.requestDirty(Dirty::Content);
    } else if (ev.code == KeyCode::Char && ev.ch >= '1' && ev.ch <= '5') {
        cursor_ = static_cast<uint8_t>(ev.ch - '1');
        ctx.requestDirty(Dirty::Content);
    } else if (ev.code == KeyCode::Char && (ev.ch == 'o' || ev.ch == 'O')) {
        net.setMode(net.isOnlineMode() ? AppMode::Offline : AppMode::Online);
        ctx.showToastTone(net.isOnlineMode() ? "Online mode" : "Offline mode", ToastTone::Info);
        ctx.requestDirty(Dirty::StatusBar | Dirty::Content | Dirty::Footer);
    } else if (ev.isSelect()) {
        if (cursor_ == 0) {
            if (net.startWps()) {
                view_ = View::Wps;
                animPhase_ = 0;
                lastAnimMs_ = millis();
                ctx.requestDirty(Dirty::StatusBar | Dirty::Content | Dirty::Footer);
            } else {
                ctx.showToastTone(net.statusText()[0] ? net.statusText() : "WPS unavailable", ToastTone::Err);
                ctx.requestDirty(Dirty::Content);
            }
        } else if (cursor_ == 1) {
            if (ctx.openModule) ctx.openModule("wifi.portal");
        } else if (cursor_ == 2) {
            if (ctx.openModule) ctx.openModule("wifi.lan");
        } else if (cursor_ == 3) {
            net.refreshSavedCount();
            savedCursor_ = 0;
            view_ = View::Saved;
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content | Dirty::Footer);
        } else if (cursor_ == 4) {
            net.setMode(net.isOnlineMode() ? AppMode::Offline : AppMode::Online);
            ctx.showToastTone(net.isOnlineMode() ? "Online mode" : "Offline mode", ToastTone::Info);
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content | Dirty::Footer);
        }
    }
    return ModuleResult::Stay;
}

void WifiSetupModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);
    if (!ctx.services) return;
    const auto& net = ctx.services->net;

    if (view_ == View::Wps) {
        const ui::Rect card{6, 21, 228, 96};
        ui::drawCard(p, t, card);
        p.drawTextMidCentered("WPS Push-Button", card.midX(), card.y + 18, t.accentBright, ui::FontRole::Title);
        p.drawTextMidCentered("No password needed", card.midX(), card.y + 34, t.ok, ui::FontRole::Micro);

        // Simple animated signal dots
        const int16_t dotY = static_cast<int16_t>(card.y + 54);
        for (uint8_t i = 0; i < 4; ++i) {
            const int16_t dx = static_cast<int16_t>(card.midX() - 21 + i * 14);
            const uint16_t col = (i <= animPhase_) ? t.accentBright : t.surfaceHi;
            p.fillCircle(dx, dotY, 4, col);
        }
        p.drawTextMidCentered("Press WPS button on router", card.midX(), card.y + 72, t.textPrimary, ui::FontRole::Micro);
        p.drawTextMidCentered("Auto-saves pair to NVS", card.midX(), card.y + 84, t.textDim, ui::FontRole::Micro);
        return;
    }

    if (view_ == View::Saved) {
        const auto saved = net.loadSaved();
        if (saved.count == 0) {
            ui::drawEmptyState(p, t, "No saved pairs", "Use WPS or Phone QR", true, Category::WiFi);
            return;
        }
        constexpr uint8_t kVisRows = 5;
        const uint8_t cur = savedCursor_ < saved.count
            ? savedCursor_
            : static_cast<uint8_t>(saved.count - 1u);
        uint8_t scrollOff = 0;
        if (saved.count > kVisRows && cur >= kVisRows) {
            scrollOff = static_cast<uint8_t>(cur - kVisRows + 1u);
        }
        const bool scroll = saved.count > kVisRows;
        const int16_t rowW = static_cast<int16_t>(ui::Layout::kW - (scroll ? 16 : 12));
        const int16_t startY = 22;
        for (uint8_t v = 0; v < kVisRows; ++v) {
            const uint8_t i = static_cast<uint8_t>(scrollOff + v);
            if (i >= saved.count) break;
            const ui::Rect r{6, static_cast<int16_t>(startY + v * 19), rowW, 17};
            if (!p.intersects(r.y, r.h)) continue;
            const bool sel = (i == cur);
            const bool isCur = net.isConnected() && strcmp(net.currentSsid(), saved.entries[i].ssid) == 0;
            const char* tag = isCur ? "LIVE" : (saved.entries[i].password[0] ? "SAVED" : "OPEN");
            ui::drawListRow(p, t, r, saved.entries[i].ssid, tag, isCur ? t.ok : t.textDim, sel, false, 10, 4);
        }
        if (scroll) {
            ui::drawScrollbar(p, t, ui::Layout::kW - 6, startY + 1, 92,
                              saved.count, kVisRows, scrollOff, true);
        }
        return;
    }

    // Status pill header (y=20..36)
    if (p.intersects(20, 17)) {
        const ui::Rect bar{6, 20, 228, 16};
        char statusLine[56]{};
        uint16_t stColor = t.textSecondary;
        if (!net.isOnlineMode()) {
            snprintf(statusLine, sizeof(statusLine), "OFFLINE · radio off");
            stColor = t.warn;
        } else if (net.isConnected()) {
            snprintf(statusLine, sizeof(statusLine), "ON · %.16s  %.15s", net.currentSsid(), net.currentIp());
            stColor = t.ok;
        } else {
            snprintf(statusLine, sizeof(statusLine), "ONLINE · %.38s", net.statusText());
            stColor = t.accentBright;
        }
        p.fillRoundRect(bar, 5, t.surface);
        p.drawTextEllipsized(statusLine, 12, bar.midY(), 216, stColor, ui::FontRole::Micro);
    }

    // 5 clean rows (y=39..117)
    char savedBadge[16]{};
    snprintf(savedBadge, sizeof(savedBadge), "%u pair%s",
             static_cast<unsigned>(net.savedCount()),
             net.savedCount() == 1 ? "" : "s");
    const char* modeLabel = net.isOnlineMode() ? "Switch to Offline" : "Switch to Online";
    const char* modeBadge = net.isOnlineMode() ? "ONLINE" : "OFFLINE";

    const char* labels[kMenuItems] = {
        "1 WPS (no pass)",
        "2 Phone / Mac QR",
        "3 Scan & join",
        "4 Saved networks",
        modeLabel,
    };
    const char* badges[kMenuItems] = {
        "BUTTON",
        "Tab/Esc",
        "PLAIN",
        savedBadge,
        modeBadge,
    };

    for (uint8_t i = 0; i < kMenuItems; ++i) {
        const int16_t y = static_cast<int16_t>(39 + i * 16);
        if (!p.intersects(y, 14)) continue;
        const bool sel = (i == cursor_);
        const ui::Rect r{6, y, 228, 14};
        p.fillRoundRect(r, 4, sel ? t.accent : t.surface);
        p.drawTextMidLeft(labels[i], 12, r.midY(), sel ? t.onAccent : t.textPrimary, ui::FontRole::Micro);
        const uint16_t bc = sel ? t.onAccent
                                : (i == 0 ? t.ok : (i == 4 && !net.isOnlineMode() ? t.warn : t.textDim));
        p.drawTextMidRight(badges[i], 228, r.midY(), bc, ui::FontRole::Micro);
    }
}

void WifiSetupModule::onExit(AppContext& ctx) {
    if (view_ == View::Wps && ctx.services) {
        ctx.services->net.cancelWps();
    }
}

bool WifiSetupModule::statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const {
    if (!ctx.services) return false;
    const auto& net = ctx.services->net;
    const auto& t = ctx.getTheme(ctx.config);
    if (!net.isOnlineMode()) {
        snprintf(out, maxLen, "OFF");
        outColor = t.warn;
        return true;
    }
    if (net.state() == NetState::WpsListening) {
        snprintf(out, maxLen, "WPS");
        outColor = t.accentBright;
        return true;
    }
    if (net.isConnected()) {
        snprintf(out, maxLen, "WIFI");
        outColor = t.ok;
        return true;
    }
    return false;
}

const ui::KeyHint* WifiSetupModule::footerHints(size_t& outCount) const {
    if (view_ == View::Wps) {
        static constexpr ui::KeyHint kH[] = {{"Esc", "Cancel"}};
        outCount = 1;
        return kH;
    }
    if (view_ == View::Saved) {
        static constexpr ui::KeyHint kH[] = {{"Ent", "Join"}, {"X", "Del"}, {"Esc", "Back"}};
        outCount = 3;
        return kH;
    }
    static constexpr ui::KeyHint kH[] = {{"Ent", "Open"}, {"O", "Mode"}, {"Esc", "Back"}};
    outCount = 3;
    return kH;
}

} // namespace krax
