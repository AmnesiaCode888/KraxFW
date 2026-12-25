#include "WifiDeauthModule.hpp"
#include "core/FinderModel.hpp"
#include "core/LanModel.hpp"
#include "services/ServiceHub.hpp"

namespace krax {

bool WifiDeauthModule::setClientMac(const char* text) {
    if (!text) return false;
    unsigned v[6]{};
    char tail = 0;
    if (sscanf(text, "%x:%x:%x:%x:%x:%x%c", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &tail) != 6) return false;
    if (v[0] > 255 || v[1] > 255 || v[2] > 255 || v[3] > 255 || v[4] > 255 || v[5] > 255) return false;
    for (uint8_t i = 0; i < 6; ++i) config_.client[i] = static_cast<uint8_t>(v[i]);
    broadcast_ = false;
    return true;
}

namespace {
WifiDeauthModule* s_editorOwner = nullptr;

void commitClient(void*, const char* text) {
    if (s_editorOwner) s_editorOwner->setClientMac(text);
}
}

void WifiDeauthModule::onMount(ui::UiHost& host) {
    auto& target = FinderBridge::pending();
    if (target.valid && target.source == FinderSource::WifiAttack) {
        memcpy(config_.bssid, target.mac, 6);
        config_.channel = target.channel;
        snprintf(ssid_, sizeof(ssid_), "%s", target.name);
    } else {
        snprintf(ssid_, sizeof(ssid_), "No target selected");
    }
    FinderBridge::clear();
    if (host.services().deauth.stats().running) host.services().deauth.stop();
    host.invalidate(Dirty::All);
}

void WifiDeauthModule::onUnmount(ui::UiHost& host) {
    host.services().deauth.stop();
    running_ = false;
}

void WifiDeauthModule::onTick(ui::UiHost& host, uint32_t nowMs) {
    if (running_ && !host.services().deauth.stats().running) {
        running_ = false;
        host.services().deauth.stop();
        host.toast("Deauth series complete", ToastTone::Ok);
        host.invalidate(Dirty::All);
    } else if (running_ && nowMs - lastDrawMs_ >= 250) {
        lastDrawMs_ = nowMs;
        host.invalidate(Dirty::Content | Dirty::StatusBar);
    }
}

bool WifiDeauthModule::statusChip(const ui::UiHost& host, char* out, size_t n, uint16_t& color) const {
    const auto stats = host.services().deauth.stats();
    color = stats.running ? host.theme().ok : host.theme().warn;
    snprintf(out, n, "%s %lu", stats.running ? "TX" : "IDLE", static_cast<unsigned long>(stats.txOk));
    return true;
}

ui::ScreenResult WifiDeauthModule::onAction(ui::UiHost& host, const ui::InputAction& action) {
    if (action.isBack() && !running_) return ui::ScreenResult::Pop;
    if ((action.isBack() || action.isSelect()) && running_) {
        host.services().deauth.stop();
        running_ = false;
        host.toast("Deauth stopped", ToastTone::Info);
        host.invalidate(Dirty::All);
        return ui::ScreenResult::Stay;
    }
    if (action.isUp() || action.isDown()) {
        field_ = (field_ + (action.isUp() ? 3 : 1)) % 4;
    } else if (action.isLeft() || action.isRight()) {
        const int d = action.isRight() ? 1 : -1;
        if (field_ == 0) {
            static const uint8_t values[] = {1, 3, 5, 10};
            uint8_t at = 0;
            while (at < 3 && values[at] != config_.burst) ++at;
            config_.burst = values[(at + (d > 0 ? 1 : 3)) % 4];
        } else if (field_ == 1) {
            config_.intervalMs = static_cast<uint16_t>(config_.intervalMs + d * 100);
            if (config_.intervalMs < 100) config_.intervalMs = 100;
            if (config_.intervalMs > 2000) config_.intervalMs = 2000;
        } else if (field_ == 2) {
            config_.durationSec = static_cast<uint16_t>(config_.durationSec + d * 5);
            if (config_.durationSec < 5) config_.durationSec = 5;
            if (config_.durationSec > 60) config_.durationSec = 60;
        } else {
            broadcast_ = !broadcast_;
            if (broadcast_) memset(config_.client, 0xFF, 6);
        }
    } else if (action.isSelect() && field_ == 3 && !broadcast_) {
        char mac[18]; lan::formatMac(mac, config_.client);
        s_editorOwner = this;
        host.openTextEditor(ui::TextEditorRequest{"Client MAC", mac, 17, nullptr, commitClient,
                                                  nullptr, "AA:BB:CC:DD:EE:FF"});
    } else if (action.isAction()) {
        bool targetValid = false;
        for (uint8_t b : config_.bssid) targetValid |= b != 0;
        bool clientValid = broadcast_;
        for (uint8_t b : config_.client) clientValid |= b != 0;
        if (!targetValid || !clientValid) {
            host.toast("Select target and client MAC", ToastTone::Warn);
        } else if (host.services().wifiSpoof.isRunning()) {
            host.toast("Stop AP spoofer first", ToastTone::Warn);
        } else if (host.services().deauth.start(host.services().net, config_)) {
            running_ = true;
            host.toast("Own-network test started", ToastTone::Ok);
        } else {
            host.toast("WiFi busy or invalid config", ToastTone::Err);
        }
    }
    host.invalidate(Dirty::All);
    return ui::ScreenResult::Stay;
}

void WifiDeauthModule::onDraw(const ui::UiHost& host, ui::BandPainter& p) {
    using ui::FontRole;
    const auto& t = host.theme();
    p.drawTextEllipsized(ssid_, 6, 38, 198, t.textPrimary, FontRole::Title);
    char mac[18]; lan::formatMac(mac, config_.bssid);
    char line[96];
    snprintf(line, sizeof(line), "CH %u  %s", static_cast<unsigned>(config_.channel), mac);
    p.drawText(line, 6, 55, t.textSecondary, FontRole::Micro);
    const auto stats = host.services().deauth.stats();
    snprintf(line, sizeof(line), "%sBurst: %u", field_ == 0 ? "> " : "  ", static_cast<unsigned>(config_.burst));
    p.drawText(line, 6, 73, field_ == 0 ? t.accentBright : t.textPrimary);
    snprintf(line, sizeof(line), "%sEvery: %ums", field_ == 1 ? "> " : "  ", static_cast<unsigned>(config_.intervalMs));
    p.drawText(line, 6, 86, field_ == 1 ? t.accentBright : t.textPrimary);
    snprintf(line, sizeof(line), "%sLimit: %us", field_ == 2 ? "> " : "  ", static_cast<unsigned>(config_.durationSec));
    p.drawText(line, 6, 99, field_ == 2 ? t.accentBright : t.textPrimary);
    snprintf(line, sizeof(line), "%sClient: %s", field_ == 3 ? "> " : "  ",
             broadcast_ ? "broadcast" : "unicast");
    p.drawText(line, 6, 112, field_ == 3 ? t.accentBright : t.textPrimary);
    snprintf(line, sizeof(line), "Sent %lu   Failed %lu", static_cast<unsigned long>(stats.txOk),
             static_cast<unsigned long>(stats.txFailed));
    p.drawText(line, 6, 129, stats.txFailed ? t.warn : t.ok, FontRole::Micro);
}

const ui::KeyHint* WifiDeauthModule::footerHints(size_t& n) const {
    static constexpr ui::KeyHint idle[] = {{"\x18\x19", "Edit"}, {"\x1b\x1a", "Change"}, {"Enter", "Run"}, {"Esc", "Back"}};
    static constexpr ui::KeyHint live[] = {{"Esc", "Stop"}};
    n = running_ ? 1 : 4;
    return running_ ? live : idle;
}

} // namespace krax
