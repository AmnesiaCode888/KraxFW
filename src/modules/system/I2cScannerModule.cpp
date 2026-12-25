#include "I2cScannerModule.hpp"
#include "hal/BoardPins.hpp"
#include "hal/Peripherals.hpp"
#include "ui/Layout.hpp"
#include <Wire.h>
#include <cstdio>

namespace krax {

void I2cScannerModule::onEnter(AppContext& ctx) {
    useGrove_ = false;
    runScan(ctx);
}

bool I2cScannerModule::statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const {
    const auto& t = ctx.getTheme(ctx.config);
    outColor = useGrove_ ? t.warn : t.accentBright;
    snprintf(out, maxLen, "%s %u", useGrove_ ? "EXT" : "INT", static_cast<unsigned>(foundCount_));
    return true;
}

void I2cScannerModule::runScan(AppContext& ctx) {
    foundCount_ = 0;
    if (!useGrove_) {
        foundCount_ = ctx.hal.i2c.scan(found_, kMaxFound);
    } else {
        I2cBus groveBus;
        if (groveBus.begin(Wire1, BoardPins::kGroveSda, BoardPins::kGroveScl, 100000)) {
            foundCount_ = groveBus.scan(found_, kMaxFound);
            groveBus.end();
        }
    }
    list_.selected = 0;
    list_.scrollOffset = 0;
    list_.configure(static_cast<uint16_t>(foundCount_), 4);
    ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
}

ModuleResult I2cScannerModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (ev.isBack()) return ModuleResult::Exit;

    if (ev.type == KeyEventType::Press && ev.code == KeyCode::Tab) {
        useGrove_ = !useGrove_;
        runScan(ctx);
        ctx.showToastTone(useGrove_ ? "Grove G2/G1" : "Internal G8/G9", ToastTone::Info);
        return ModuleResult::Stay;
    }

    if (ev.type == KeyEventType::Press && ev.isSelect()) {
        runScan(ctx);
        ctx.showToastTone("Rescanned", ToastTone::Ok);
        return ModuleResult::Stay;
    }

    if (ev.isUp() || ev.isDown() || ev.isLeft() || ev.isRight()) {
        if (list_.move((ev.isUp() || ev.isLeft()) ? -1 : 1, true)) {
            ctx.requestDirty(Dirty::Content);
        }
    }
    return ModuleResult::Stay;
}

void I2cScannerModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);

    const int16_t hdrY = static_cast<int16_t>(ui::Layout::kContentY + 4);
    if (p.intersects(hdrY, 16)) {
        ui::drawCard(p, t, {6, hdrY, 228, 16});
        p.drawTextMidLeft(useGrove_ ? "Grove Bus · G2/G1" : "Internal Bus · G8/G9",
                          10, static_cast<int16_t>(hdrY + 8), t.textSecondary, ui::FontRole::Micro);
        char cntBuf[14];
        snprintf(cntBuf, sizeof(cntBuf), "%u FOUND", static_cast<unsigned>(foundCount_));
        ui::drawBadge(p, t, ui::Layout::kW - 8, static_cast<int16_t>(hdrY + 8),
                      cntBuf, useGrove_ ? t.bg : t.accentBright, useGrove_ ? t.warn : t.accentSoft);
    }

    if (foundCount_ == 0) {
        ui::drawEmptyState(p, t, "No I2C devices",
                           useGrove_ ? "Check Grove G2/G1 wiring" : "Enter to rescan G8/G9",
                           false, Category::System, {6, 39, 228, 79});
        return;
    }

    const int16_t startY = static_cast<int16_t>(ui::Layout::kContentY + 23);
    const int16_t rowH = 18;
    const int16_t gap = 2;
    const bool showScroll = foundCount_ > list_.visibleRows;
    const int16_t rowW = static_cast<int16_t>(ui::Layout::kW - (showScroll ? 16 : 12));

    for (uint16_t v = 0; v < list_.visibleRows; ++v) {
        const uint16_t idx = static_cast<uint16_t>(list_.scrollOffset + v);
        if (idx >= foundCount_) break;
        const bool sel = (idx == list_.selected);
        const ui::Rect r{6, static_cast<int16_t>(startY + v * (rowH + gap)), rowW, rowH};
        if (!p.intersects(r.y, r.h)) continue;
        const int16_t cy = r.midY();

        if (sel) {
            p.fillRoundRect(r, 6, t.accent);
        } else {
            ui::drawCard(p, t, r);
        }

        char addrBuf[8];
        snprintf(addrBuf, sizeof(addrBuf), "0x%02X", found_[idx]);
        p.drawTextMidLeft(addrBuf, static_cast<int16_t>(r.x + 10), cy,
                          sel ? t.onAccent : t.accentBright, ui::FontRole::Mono);
        p.drawTextEllipsized(knownI2cDeviceName(found_[idx]),
                             static_cast<int16_t>(r.x + 48), cy,
                             static_cast<int16_t>(r.w - 56),
                             sel ? t.onAccent : t.textPrimary,
                             sel ? ui::FontRole::Title : ui::FontRole::Body);
    }

    if (showScroll) {
        ui::drawScrollbar(p, t, ui::Layout::kW - 6, static_cast<int16_t>(startY + 2), 76,
                          list_.count, list_.visibleRows, list_.scrollOffset, true);
    }
}

const ui::KeyHint* I2cScannerModule::footerHints(size_t& outCount) const {
    static constexpr ui::KeyHint kHints[] = {
        {"Tab", "Bus"}, {"Ent", "Scan"}, {"Esc", "Back"}
    };
    outCount = 3;
    return kHints;
}

} // namespace krax
