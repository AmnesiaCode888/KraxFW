#include "WifiLabPortalModule.hpp"
#include "core/AnimMath.hpp"
#include "services/LabPortalService.hpp"
#include "services/PortalSubmissionStore.hpp"
#include "services/ServiceHub.hpp"
#include <cstdio>

namespace krax {

namespace {
constexpr uint8_t kVisibleRows = 4;
constexpr uint16_t kClearConfirmId = 0x5041; // 'PA'
}

void WifiLabPortalModule::onMount(ui::UiHost& host) {
    running_ = false;
    scroll_ = 0;
    startMs_ = host.nowMs();
    lastDrawMs_ = startMs_;
    if (host.services().labPortal.running()) host.services().labPortal.stop();
    host.invalidate(Dirty::All);
}

void WifiLabPortalModule::onUnmount(ui::UiHost& host) {
    host.services().labPortal.stop();
    running_ = false;
}

void WifiLabPortalModule::onTick(ui::UiHost& host, uint32_t nowMs) {
    if (!running_) return;
    host.services().labPortal.poll();
    if ((nowMs - lastDrawMs_) >= 400) {
        lastDrawMs_ = nowMs;
        host.invalidate(Dirty::Content | Dirty::StatusBar);
    }
}

int8_t WifiLabPortalModule::scanRailPhase(uint32_t nowMs) const {
    if (!running_) return -1;
    return pingPongPhase(nowMs - startMs_);
}

bool WifiLabPortalModule::statusChip(const ui::UiHost& host, char* out, size_t n, uint16_t& color) const {
    color = running_ ? host.theme().ok : host.theme().warn;
    snprintf(out, n, "%s", running_ ? "AP ON" : "IDLE");
    return true;
}

ui::ScreenResult WifiLabPortalModule::onAction(ui::UiHost& host, const ui::InputAction& action) {
    auto& svc = host.services().labPortal;
    if (action.isBack()) {
        if (running_) {
            svc.stop();
            running_ = false;
            host.toast("Portal stopped", ToastTone::Info);
            host.invalidate(Dirty::All);
            return ui::ScreenResult::Stay;
        }
        return ui::ScreenResult::Pop;
    }
    if (action.isAction() && action.isPress()) {
        if (!running_) {
            if (host.services().wifiSpoof.isRunning() || host.services().probe.running()) {
                host.toast("Stop other Wi-Fi tool first", ToastTone::Warn);
            } else if (svc.start(host.services().net)) {
                running_ = true;
                startMs_ = host.nowMs();
                lastDrawMs_ = startMs_;
                host.toast("Portal live on 192.168.4.1", ToastTone::Ok);
            } else {
                host.toast("WiFi busy or start failed", ToastTone::Err);
            }
        } else {
            svc.stop();
            running_ = false;
            host.toast("Portal stopped", ToastTone::Info);
        }
        host.invalidate(Dirty::All);
        return ui::ScreenResult::Stay;
    }
    if (action.isUp() || action.isDown()) {
        const uint8_t total = PortalSubmissionStore::count();
        if (total <= kVisibleRows) scroll_ = 0;
        else {
            const uint8_t maxScroll = static_cast<uint8_t>(total - kVisibleRows);
            if (action.isUp()) scroll_ = scroll_ == 0 ? maxScroll : static_cast<uint8_t>(scroll_ - 1);
            else scroll_ = scroll_ >= maxScroll ? 0 : static_cast<uint8_t>(scroll_ + 1);
        }
        host.invalidate(Dirty::Content);
        return ui::ScreenResult::Stay;
    }
    if (action.isDelete() && action.isPress()) {
        if (PortalSubmissionStore::count() == 0) {
            host.toast("Nothing to clear", ToastTone::Info);
        } else if (host.isConfirming(kClearConfirmId)) {
            PortalSubmissionStore::clear();
            scroll_ = 0;
            host.clearConfirm();
            host.toast("Submissions cleared", ToastTone::Info);
            host.invalidate(Dirty::All);
        } else {
            host.requestConfirm(kClearConfirmId, 2500);
            host.toast("Press Del again to clear", ToastTone::Warn);
        }
        return ui::ScreenResult::Stay;
    }
    return ui::ScreenResult::Stay;
}

void WifiLabPortalModule::onDraw(const ui::UiHost& host, ui::BandPainter& p) {
    using ui::FontRole;
    const auto& t = host.theme();
    const uint8_t total = PortalSubmissionStore::count();
    char line[72];

    p.drawTextMidLeft("Own-network test only", 6, 23, t.warn, FontRole::Micro);
    if (running_) {
        snprintf(line, sizeof(line), "SSID %.16s  http://%.16s", LabPortalService::kApSsid,
                 LabPortalService::kPortalHost);
    } else {
        snprintf(line, sizeof(line), "Tab start AP + captive portal");
    }
    p.drawTextEllipsized(line, 6, 36, 228, running_ ? t.textPrimary : t.textDim, FontRole::Micro);

    snprintf(line, sizeof(line), "Hits %lu   Clients %u   Saved %u",
             static_cast<unsigned long>(host.services().labPortal.hits()),
             static_cast<unsigned>(running_ ? host.services().labPortal.clients() : 0),
             static_cast<unsigned>(total));
    p.drawText(line, 6, 51, t.textSecondary, FontRole::Micro);

    if (total == 0) {
        p.drawText("No submissions yet", 6, 76, t.textDim, FontRole::Micro);
        return;
    }
    for (uint8_t i = 0; i < kVisibleRows; ++i) {
        const uint8_t idx = static_cast<uint8_t>(scroll_ + i);
        PortalSubmissionStore::Entry e{};
        if (!PortalSubmissionStore::get(idx, e)) break;
        const int16_t y = 66 + i * 16;
        p.drawTextEllipsized(e.ssid, 6, y, 128, t.textPrimary, FontRole::Mono);
        const size_t plen = strlen(e.pass);
        char mask[10]{};
        const size_t shown = plen > 8 ? 8 : plen;
        for (size_t k = 0; k < shown; ++k) mask[k] = '*';
        snprintf(line, sizeof(line), "%s (%u)", shown ? mask : "(open)", static_cast<unsigned>(plen));
        p.drawTextMidRight(line, 232, y, t.accentBright, FontRole::Micro);
    }
}

const ui::KeyHint* WifiLabPortalModule::footerHints(size_t& n) const {
    static constexpr ui::KeyHint idle[] = {{"Tab", "Start"}, {"Esc", "Back"}};
    static constexpr ui::KeyHint live[] = {{"\x18\x19", "Scroll"}, {"Del", "Clear"}, {"Tab", "Stop"}, {"Esc", "Stop"}};
    n = running_ ? 4 : 2;
    return running_ ? live : idle;
}

} // namespace krax
