#include "PowerInfoModule.hpp"
#include "services/ServiceHub.hpp"
#include "ui/Components.hpp"
#include <cstdio>

namespace krax {

void PowerInfoModule::onMount(ui::UiHost& host) {
    lastRefreshMs_ = 0;
    confirmingSnapshot_ = false;
    host.services().power.refresh(host.nowMs());
    host.invalidate(Dirty::All);
}

void PowerInfoModule::onTick(ui::UiHost& host, uint32_t nowMs) {
    confirmingSnapshot_ = host.isConfirming(kConfirmSleepId);
    if ((nowMs - lastRefreshMs_) >= 750u) {
        lastRefreshMs_ = nowMs;
        host.invalidate(Dirty::Content);
    }
}

ui::ScreenResult PowerInfoModule::onAction(ui::UiHost& host, const ui::InputAction& action) {
    if (action.isBack()) {
        if (host.isConfirming(kConfirmSleepId)) {
            host.clearConfirm();
            confirmingSnapshot_ = false;
            host.invalidate(Dirty::Content | Dirty::Footer);
            return ui::ScreenResult::Stay;
        }
        return ui::ScreenResult::Pop;
    }

    if (action.isAction()) {
        host.services().power.resetMinMax();
        host.toast("Min/Max reset", ToastTone::Ok);
        host.invalidate(Dirty::Content);
        return ui::ScreenResult::Stay;
    }

    if (action.isSelect() && action.isPress()) {
        if (!host.isConfirming(kConfirmSleepId)) {
            host.requestConfirm(kConfirmSleepId, 2500u);
            confirmingSnapshot_ = true;
            host.invalidate(Dirty::Content | Dirty::Footer);
            return ui::ScreenResult::Stay;
        }
        host.clearConfirm();
        host.services().power.enterDeepSleep();
        return ui::ScreenResult::Stay;
    }

    return ui::ScreenResult::Stay;
}

void PowerInfoModule::onDraw(const ui::UiHost& host, ui::BandPainter& p) {
    const auto& t = host.theme();
    const auto& panel = host.profile().panelRect();
    const auto& pw = host.services().power.telemetry();
    const bool confirmSleep = host.isConfirming(kConfirmSleepId);

    uint16_t stateCol = t.ok;
    if (pw.state == PowerState::Charging || pw.state == PowerState::UsbOrFull) {
        stateCol = t.accentBright;
    } else if (pw.percent <= 15) {
        stateCol = t.danger;
    } else if (pw.percent <= 30) {
        stateCol = t.warn;
    }

    const bool charging = (pw.state == PowerState::Charging);
    const bool sleepy = confirmSleep || (pw.percent <= 15 && !charging);

    char pctBuf[10];
    char mvBuf[16];
    snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(pw.percent));
    snprintf(mvBuf, sizeof(mvBuf), "%u mV", pw.filteredMv);

    ui::HeroBannerSpec hero{};
    hero.valueText = pctBuf;
    hero.subText = powerStateLabel(pw.state);
    hero.subColor = stateCol;
    hero.rightTopLabel = "ADC1 G10";
    hero.rightValue = mvBuf;
    hero.rightValueColor = t.accentBright;
    hero.badge = confirmSleep ? "CONFIRM?" : nullptr;
    hero.badgeFg = t.bg;
    hero.badgeBg = t.warn;
    hero.hasProgress = true;
    hero.progressPct = pw.percent;
    hero.progressColor = stateCol;
    hero.hasByteMood = true;
    hero.mood = sleepy ? ui::ByteMood::Sleep : (charging ? ui::ByteMood::Happy : ui::ByteMood::Alert);
    hero.animFrame = static_cast<uint8_t>((lastRefreshMs_ / 750u) % 12u);
    hero.iconLift = (charging && !sleepy && (lastRefreshMs_ / 750u) % 2u) ? 3 : 0;

    ui::drawHeroBanner(p, t, {panel.x, panel.y, panel.w, 48}, hero);

    char rawVal[16];
    char rangeVal[16];
    char trendVal[16];
    snprintf(rawVal, sizeof(rawVal), "%u mV", pw.rawMv);
    snprintf(rangeVal, sizeof(rangeVal), "%u.%02u–%u.%02u",
             pw.minMv / 1000u, (pw.minMv % 1000u) / 10u,
             pw.maxMv / 1000u, (pw.maxMv % 1000u) / 10u);
    snprintf(trendVal, sizeof(trendVal), "%+d mV", static_cast<int>(pw.deltaMv));

    const uint16_t trendCol = pw.deltaMv >= 10 ? t.ok : (pw.deltaMv <= -10 ? t.warn : t.textPrimary);
    const ui::MetricTile tiles[3] = {
        {"Raw",   rawVal,   t.textPrimary},
        {"Range", rangeVal, t.textSecondary},
        {"Trend", trendVal, trendCol},
    };
    ui::drawMetricGrid(p, t, {panel.x, static_cast<int16_t>(panel.y + 51), panel.w, 44}, tiles, 3);
}

const ui::KeyHint* PowerInfoModule::footerHints(size_t& outCount) const {
    if (confirmingSnapshot_) {
        static constexpr ui::KeyHint kConfirm[] = {{"Ent", "Sleep"}, {"Esc", "Cancel"}};
        outCount = 2;
        return kConfirm;
    }
    static constexpr ui::KeyHint kHints[] = {{"Tab", "Reset"}, {"Ent", "Sleep"}, {"Esc", "Back"}};
    outCount = 3;
    return kHints;
}

} // namespace krax
