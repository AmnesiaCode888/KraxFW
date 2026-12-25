#include "WifiProbeModule.hpp"
#include "core/AnimMath.hpp"
#include "services/ServiceHub.hpp"
#include "services/WifiProbeService.hpp"
#include <cstdio>

namespace krax {

namespace {
constexpr uint8_t kVisibleRows = 5;
}

void WifiProbeModule::onMount(ui::UiHost& host) {
    running_ = false;
    scroll_ = 0;
    startMs_ = host.nowMs();
    lastDrawMs_ = startMs_;
    if (host.services().probe.running()) host.services().probe.stop();
    host.invalidate(Dirty::All);
}

void WifiProbeModule::onUnmount(ui::UiHost& host) {
    host.services().probe.stop();
    running_ = false;
}

void WifiProbeModule::onTick(ui::UiHost& host, uint32_t nowMs) {
    if (!running_) return;
    host.services().probe.poll(nowMs);
    if ((nowMs - lastDrawMs_) >= 300) {
        lastDrawMs_ = nowMs;
        host.invalidate(Dirty::Content | Dirty::StatusBar);
    }
}

int8_t WifiProbeModule::scanRailPhase(uint32_t nowMs) const {
    if (!running_) return -1;
    return pingPongPhase(nowMs - startMs_);
}

bool WifiProbeModule::statusChip(const ui::UiHost& host, char* out, size_t n, uint16_t& color) const {
    const auto& svc = host.services().probe;
    color = running_ ? host.theme().ok : host.theme().warn;
    snprintf(out, n, "%s CH%u", running_ ? "RX" : "IDLE", static_cast<unsigned>(svc.channel()));
    return true;
}

ui::ScreenResult WifiProbeModule::onAction(ui::UiHost& host, const ui::InputAction& action) {
    auto& svc = host.services().probe;
    if (action.isBack()) {
        if (running_) {
            svc.stop();
            running_ = false;
            host.toast("Sniffer stopped", ToastTone::Info);
            host.invalidate(Dirty::All);
            return ui::ScreenResult::Stay;
        }
        return ui::ScreenResult::Pop;
    }
    if (action.isAction() && action.isPress()) {
        if (!running_) {
            if (svc.start(host.services().net)) {
                running_ = true;
                scroll_ = 0;
                startMs_ = host.nowMs();
                host.toast("Listening for probes", ToastTone::Ok);
            } else {
                host.toast("WiFi busy or start failed", ToastTone::Err);
            }
        } else {
            svc.stop();
            running_ = false;
            host.toast("Sniffer stopped", ToastTone::Info);
        }
        host.invalidate(Dirty::All);
        return ui::ScreenResult::Stay;
    }
    if (action.isUp() || action.isDown()) {
        const uint8_t total = svc.count();
        if (total <= kVisibleRows) scroll_ = 0;
        else {
            const uint8_t maxScroll = static_cast<uint8_t>(total - kVisibleRows);
            if (action.isUp()) scroll_ = scroll_ == 0 ? maxScroll : static_cast<uint8_t>(scroll_ - 1);
            else scroll_ = scroll_ >= maxScroll ? 0 : static_cast<uint8_t>(scroll_ + 1);
        }
        host.invalidate(Dirty::Content);
        return ui::ScreenResult::Stay;
    }
    if (action.isSelect() && action.isPress() && running_) {
        svc.clear();
        scroll_ = 0;
        host.toast("Table cleared", ToastTone::Info);
        host.invalidate(Dirty::All);
    }
    return ui::ScreenResult::Stay;
}

void WifiProbeModule::onDraw(const ui::UiHost& host, ui::BandPainter& p) {
    using ui::FontRole;
    const auto& t = host.theme();
    const auto& svc = host.services().probe;
    const uint8_t total = svc.count();
    uint16_t dropped = svc.dropped();
    char line[64];

    snprintf(line, sizeof(line), "%s  %u dev  %u drop", running_ ? "PASSIVE" : "STANDBY",
             static_cast<unsigned>(total), static_cast<unsigned>(dropped));
    p.drawText(line, 6, 24, running_ ? t.ok : t.textSecondary, FontRole::Micro);
    if (total == 0) {
        p.drawText("Tab start/stop  Enter clear", 6, 54, t.textDim, FontRole::Micro);
        return;
    }
    for (uint8_t i = 0; i < kVisibleRows; ++i) {
        const uint8_t idx = static_cast<uint8_t>(scroll_ + i);
        probe::ProbeTable::Device d{};
        if (!svc.get(idx, d)) break;
        const int16_t y = 38 + i * 17;
        snprintf(line, sizeof(line), "%02X:%02X:%02X:%02X:%02X:%02X",
                 d.mac[0], d.mac[1], d.mac[2], d.mac[3], d.mac[4], d.mac[5]);
        p.drawText(line, 6, y, t.textPrimary, FontRole::Mono);
        snprintf(line, sizeof(line), "%d CH%u", static_cast<int>(d.rssi), static_cast<unsigned>(d.channel));
        p.drawText(line, 126, y, t.accentBright, FontRole::Micro);
        const char* ssid = d.ssidCount ? d.ssids[0] : "(hidden)";
        p.drawTextEllipsized(ssid, 166, y, 68, t.textSecondary, FontRole::Micro);
    }
}

const ui::KeyHint* WifiProbeModule::footerHints(size_t& n) const {
    static constexpr ui::KeyHint idle[] = {{"Tab", "Start"}, {"Esc", "Back"}};
    static constexpr ui::KeyHint live[] = {{"\x18\x19", "Scroll"}, {"Ent", "Clear"}, {"Tab", "Stop"}, {"Esc", "Stop"}};
    n = running_ ? 4 : 2;
    return running_ ? live : idle;
}

} // namespace krax
