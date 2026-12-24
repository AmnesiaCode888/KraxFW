#include "PowerInfoModule.hpp"
#include "ui/Layout.hpp"
#include <cstdio>

namespace krax {

void PowerInfoModule::onEnter(AppContext& ctx) {
    lastRefreshMs_ = 0;
    confirmSleep_ = false;
    ctx.hal.power.update(millis(), true);
    ctx.requestDirty(Dirty::All);
}

void PowerInfoModule::onTick(AppContext& ctx, uint32_t nowMs) {
    if (confirmSleep_ && static_cast<int32_t>(nowMs - confirmUntilMs_) >= 0) {
        confirmSleep_ = false;
        ctx.requestDirty(Dirty::Footer);
    }
    if ((nowMs - lastRefreshMs_) >= 750u) {
        lastRefreshMs_ = nowMs;
        ctx.requestDirty(Dirty::Content);
    }
}

ModuleResult PowerInfoModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (ev.isBack()) {
        if (confirmSleep_) {
            confirmSleep_ = false;
            ctx.requestDirty(Dirty::Footer);
            return ModuleResult::Stay;
        }
        return ModuleResult::Exit;
    }

    if (ev.isPressOrRepeat() && ev.code == KeyCode::Tab) {
        ctx.hal.power.resetMinMax();
        ctx.showToastTone("Min/Max reset", ToastTone::Ok);
        ctx.requestDirty(Dirty::Content);
        return ModuleResult::Stay;
    }

    if (ev.isSelect()) {
        const uint32_t now = millis();
        if (!confirmSleep_ || static_cast<int32_t>(now - confirmUntilMs_) >= 0) {
            confirmSleep_ = true;
            confirmUntilMs_ = now + 2500u;
            ctx.requestDirty(Dirty::Footer);
            return ModuleResult::Stay;
        }
        confirmSleep_ = false;
        ctx.hal.display.sleep();
        ctx.hal.power.enterDeepSleep();
        return ModuleResult::Stay;
    }

    return ModuleResult::Stay;
}

void PowerInfoModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);
    const auto& pw = ctx.hal.power.telemetry();

    uint16_t stateCol = t.ok;
    if (pw.state == PowerState::Charging || pw.state == PowerState::UsbOrFull) {
        stateCol = t.accentBright;
    } else if (pw.percent <= 15) {
        stateCol = t.danger;
    } else if (pw.percent <= 30) {
        stateCol = t.warn;
    }

    // Hero % + state label on left
    char pctBuf[10];
    snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(pw.percent));
    p.drawTextMidLeft(pctBuf, 12, static_cast<int16_t>(ui::Layout::kContentY + 22),
                      t.textPrimary, ui::FontRole::Hero);
    p.drawTextMidLeft(powerStateLabel(pw.state), 12, static_cast<int16_t>(ui::Layout::kContentY + 41),
                      stateCol, ui::FontRole::Micro);

    // Wide borderless bar + EMA mV readout on right
    ui::drawProgressBar(p, t, {104, static_cast<int16_t>(ui::Layout::kContentY + 19), 128, 6},
                        pw.percent, stateCol);
    p.drawTextMidLeft("ADC1 G10", 104, static_cast<int16_t>(ui::Layout::kContentY + 38),
                      t.textDim, ui::FontRole::Micro);
    char mvBuf[16];
    snprintf(mvBuf, sizeof(mvBuf), "%u mV", pw.filteredMv);
    p.drawTextMidRight(mvBuf, 232, static_cast<int16_t>(ui::Layout::kContentY + 38),
                       t.accentBright, ui::FontRole::Mono);

    // 3 borderless tonal metric tiles
    const int16_t tileY = static_cast<int16_t>(ui::Layout::kContentY + 55);
    const int16_t tileW = 72;
    const int16_t tileH = 44;
    const int16_t gap = 4;

    char rawVal[16];
    char rangeVal[16];
    char trendVal[16];
    snprintf(rawVal, sizeof(rawVal), "%u mV", pw.rawMv);
    snprintf(rangeVal, sizeof(rangeVal), "%u.%02u–%u.%02u",
             pw.minMv / 1000u, (pw.minMv % 1000u) / 10u,
             pw.maxMv / 1000u, (pw.maxMv % 1000u) / 10u);
    snprintf(trendVal, sizeof(trendVal), "%+d mV", static_cast<int>(pw.deltaMv));

    const uint16_t trendCol = pw.deltaMv >= 10 ? t.ok : (pw.deltaMv <= -10 ? t.warn : t.textPrimary);

    struct Tile { const char* label; const char* val; uint16_t col; };
    const Tile tiles[3] = {
        {"Raw",       rawVal,   t.textPrimary},
        {"Range V",   rangeVal, t.textPrimary},
        {"Trend 15s", trendVal, trendCol},
    };

    for (int i = 0; i < 3; ++i) {
        const ui::Rect r{static_cast<int16_t>(8 + i * (tileW + gap)), tileY, tileW, tileH};
        ui::drawCard(p, t, r, false, 6);
        p.drawTextMidLeft(tiles[i].label, static_cast<int16_t>(r.x + 8), static_cast<int16_t>(r.y + 13),
                          t.textDim, ui::FontRole::Micro);
        p.drawTextEllipsized(tiles[i].val, static_cast<int16_t>(r.x + 8), static_cast<int16_t>(r.y + 30),
                             static_cast<int16_t>(r.w - 14), tiles[i].col, ui::FontRole::Mono);
    }
}

const ui::KeyHint* PowerInfoModule::footerHints(size_t& outCount) const {
    if (confirmSleep_) {
        static constexpr ui::KeyHint kConfirm[] = {{"Ent", "Confirm sleep"}, {"Esc", "Cancel"}};
        outCount = 2;
        return kConfirm;
    }
    static constexpr ui::KeyHint kHints[] = {
        {"Tab", "Reset"}, {"Ent×2", "Sleep"}, {"Esc", "Back"}
    };
    outCount = 3;
    return kHints;
}

} // namespace krax
