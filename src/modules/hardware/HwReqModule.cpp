#include "HwReqModule.hpp"
#include "hal/BoardPins.hpp"
#include "hal/I2cBus.hpp"
#include "ui/Layout.hpp"
#include <SD.h>
#include <SPI.h>
#include <Wire.h>
#include <cstdio>

namespace krax {

void drawMissingHardware(ui::BandPainter& p, const ui::Theme& t, const HwSpec& spec,
                         const char* statusOverride) {
    const ui::Rect card{8, static_cast<int16_t>(ui::Layout::kContentY + 6),
                        static_cast<int16_t>(ui::Layout::kW - 16), 94};
    ui::drawCard(p, t, card, false, 8);

    const int16_t x = static_cast<int16_t>(card.x + 11);
    const int16_t rx = static_cast<int16_t>(card.right() - 11);
    p.drawTextMidLeft("Component required", x, static_cast<int16_t>(card.y + 13),
                      t.warn, ui::FontRole::Micro);
    ui::drawBadge(p, t, rx, static_cast<int16_t>(card.y + 13),
                  statusOverride ? statusOverride : "MISSING", t.bg, t.warn);

    p.drawTextEllipsized(spec.component, x, static_cast<int16_t>(card.y + 34),
                         static_cast<int16_t>(card.w - 22), t.textPrimary, ui::FontRole::Title);

    p.drawHLine(x, static_cast<int16_t>(card.y + 47), static_cast<int16_t>(card.w - 22), t.divider);

    ui::drawKeyValueRow(p, t, x, static_cast<int16_t>(card.y + 60),
                        static_cast<int16_t>(card.w - 22), "Bus", spec.busPins, t.accentBright);
    p.drawTextEllipsized(spec.missingHint, x, static_cast<int16_t>(card.y + 79),
                         static_cast<int16_t>(card.w - 22), t.textSecondary, ui::FontRole::Micro);
}

void HwReqModule::onEnter(AppContext& ctx) {
    probeNow(ctx, false);
}

void HwReqModule::probeNow(AppContext& ctx, bool notify) {
    detected_ = false;
    extraMb_ = 0;

    switch (kind_) {
        case HwKind::Nfc: {
            I2cBus grove;
            if (grove.begin(Wire1, BoardPins::kGroveSda, BoardPins::kGroveScl, 100000)) {
                detected_ = grove.probe(0x24);
                grove.end();
            }
            break;
        }
        case HwKind::SdCard: {
            SPIClass sdSpi(HSPI);
            sdSpi.begin(BoardPins::kSdClk, BoardPins::kSdMiso, BoardPins::kSdMosi, BoardPins::kSdCs);
            if (SD.begin(BoardPins::kSdCs, sdSpi, 4000000)) {
                detected_ = (SD.cardType() != CARD_NONE);
                if (detected_) {
                    extraMb_ = static_cast<uint32_t>(SD.cardSize() / (1024ULL * 1024ULL));
                }
                SD.end();
            }
            sdSpi.end();
            break;
        }
        case HwKind::Imu:
            detected_ = ctx.hal.probes.bmi270;
            break;
        case HwKind::Audio:
            detected_ = ctx.hal.probes.es8311;
            break;
        default:
            break;
    }

    if (notify) {
        if (detected_) ctx.showToastTone("Hardware found", ToastTone::Ok);
        else if (hwSpecFor(kind_).liveCheck) ctx.showToastTone("Still missing", ToastTone::Warn);
        else ctx.showToastTone("Connect module", ToastTone::Info);
    }
    ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
}

bool HwReqModule::statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const {
    const auto& t = ctx.getTheme(ctx.config);
    outColor = detected_ ? t.ok : t.warn;
    snprintf(out, maxLen, "%s", detected_ ? "READY" : "NO HW");
    return true;
}

ModuleResult HwReqModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (ev.isBack()) return ModuleResult::Exit;
    if (ev.type == KeyEventType::Press && ev.isSelect()) {
        probeNow(ctx, true);
    }
    return ModuleResult::Stay;
}

void HwReqModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);
    const auto& spec = hwSpecFor(kind_);

    if (!detected_) {
        drawMissingHardware(p, t, spec, spec.liveCheck ? "MISSING" : "ADD-ON");
        return;
    }

    const ui::Rect card{8, static_cast<int16_t>(ui::Layout::kContentY + 6),
                        static_cast<int16_t>(ui::Layout::kW - 16), 94};
    ui::drawCard(p, t, card, false, 8);
    const int16_t x = static_cast<int16_t>(card.x + 11);
    const int16_t rx = static_cast<int16_t>(card.right() - 11);

    p.drawTextMidLeft("Hardware detected", x, static_cast<int16_t>(card.y + 13),
                      t.ok, ui::FontRole::Micro);
    ui::drawBadge(p, t, rx, static_cast<int16_t>(card.y + 13), "READY", t.bg, t.ok);
    p.drawTextEllipsized(spec.component, x, static_cast<int16_t>(card.y + 34),
                         static_cast<int16_t>(card.w - 22), t.textPrimary, ui::FontRole::Title);
    p.drawHLine(x, static_cast<int16_t>(card.y + 47), static_cast<int16_t>(card.w - 22), t.divider);

    ui::drawKeyValueRow(p, t, x, static_cast<int16_t>(card.y + 60),
                        static_cast<int16_t>(card.w - 22), "Bus", spec.busPins, t.accentBright);
    char info[32];
    if (kind_ == HwKind::SdCard && extraMb_ > 0) {
        snprintf(info, sizeof(info), "Card ready · %lu MB", static_cast<unsigned long>(extraMb_));
    } else {
        snprintf(info, sizeof(info), "Driver not loaded yet");
    }
    p.drawTextEllipsized(info, x, static_cast<int16_t>(card.y + 79),
                         static_cast<int16_t>(card.w - 22), t.textSecondary, ui::FontRole::Micro);
}

const ui::KeyHint* HwReqModule::footerHints(size_t& outCount) const {
    static constexpr ui::KeyHint live[] = {{"Ent", "Check"}, {"Esc", "Back"}};
    static constexpr ui::KeyHint passive[] = {{"Esc", "Back"}};
    const bool check = hwSpecFor(kind_).liveCheck;
    outCount = check ? 2 : 1;
    return check ? live : passive;
}

} // namespace krax
