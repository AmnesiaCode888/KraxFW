#include "SystemInfoModule.hpp"
#include "BoardConfig.hpp"
#include "ui/Layout.hpp"
#include <cstdio>

namespace krax {

void SystemInfoModule::onEnter(AppContext& ctx) {
    snap_ = captureMemorySnapshot();
    tab_ = 0;
    lastRefreshMs_ = millis();
    ctx.requestDirty(Dirty::Content | Dirty::Footer);
}

void SystemInfoModule::onTick(AppContext& ctx, uint32_t nowMs) {
    if ((nowMs - lastRefreshMs_) >= 1000u) {
        lastRefreshMs_ = nowMs;
        snap_ = captureMemorySnapshot();
        ctx.requestDirty(Dirty::Content);
    }
}

ModuleResult SystemInfoModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (ev.isBack()) return ModuleResult::Exit;
    if (!ev.isPressOrRepeat()) return ModuleResult::Stay;

    if (ev.code == KeyCode::Char && ev.ch >= '1' && ev.ch <= '3') {
        const uint8_t next = static_cast<uint8_t>(ev.ch - '1');
        if (next != tab_) {
            tab_ = next;
            ctx.requestDirty(Dirty::Content);
        }
        return ModuleResult::Stay;
    }

    if (ev.code == KeyCode::Left || ev.code == KeyCode::Up) {
        tab_ = static_cast<uint8_t>((tab_ + kTabCount - 1u) % kTabCount);
        ctx.requestDirty(Dirty::Content);
    } else if (ev.code == KeyCode::Right || ev.code == KeyCode::Down || ev.code == KeyCode::Tab) {
        tab_ = static_cast<uint8_t>((tab_ + 1u) % kTabCount);
        ctx.requestDirty(Dirty::Content);
    }
    return ModuleResult::Stay;
}

void SystemInfoModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);
    const auto& hw = ctx.hal.probes;

    // Minimal underline tab strip
    static constexpr const char* kTabs[kTabCount] = {"1 Core", "2 Memory", "3 Hardware"};
    const int16_t tabY = static_cast<int16_t>(ui::Layout::kContentY + 9);
    const int16_t tabW = 74;
    for (uint8_t i = 0; i < kTabCount; ++i) {
        const int16_t tx = static_cast<int16_t>(8 + i * (tabW + 1));
        const bool active = (i == tab_);
        p.drawTextMidCentered(kTabs[i], static_cast<int16_t>(tx + tabW / 2), tabY,
                              active ? t.textPrimary : t.textDim,
                              active ? ui::FontRole::Title : ui::FontRole::Micro);
        if (active) {
            p.fillRoundRect(static_cast<int16_t>(tx + 14), static_cast<int16_t>(ui::Layout::kContentY + 17),
                            static_cast<int16_t>(tabW - 28), 2, 1, t.accentBright);
        }
    }
    p.drawHLine(8, static_cast<int16_t>(ui::Layout::kContentY + 19), ui::Layout::kW - 16, t.divider);

    const ui::Rect card{8, static_cast<int16_t>(ui::Layout::kContentY + 25), ui::Layout::kW - 16, 74};
    ui::drawCard(p, t, card, false, 8);
    char val[32];

    if (tab_ == 0) {
        snprintf(val, sizeof(val), "%s v%s", FirmwareInfo::kName, FirmwareInfo::kVersion);
        ui::drawKeyValueRow(p, t, card.x + 11, card.y + 13, card.w - 22, "Firmware", val, t.accentBright);

        snprintf(val, sizeof(val), "%s r%u (%uC)", snap_.chipModel, snap_.chipRevision, snap_.chipCores);
        ui::drawKeyValueRow(p, t, card.x + 11, card.y + 30, card.w - 22, "Chip", val, t.textPrimary);

        snprintf(val, sizeof(val), "%lu MHz", static_cast<unsigned long>(snap_.cpuFreqMhz));
        ui::drawKeyValueRow(p, t, card.x + 11, card.y + 47, card.w - 22, "Clock", val, t.textPrimary);

        snprintf(val, sizeof(val), "%lu s", static_cast<unsigned long>(snap_.uptimeSec));
        ui::drawKeyValueRow(p, t, card.x + 11, card.y + 63, card.w - 22, "Uptime", val, t.textSecondary);
        return;
    }

    if (tab_ == 1) {
        const uint8_t heapUsedPct = snap_.totalHeap > 0
            ? static_cast<uint8_t>(((snap_.totalHeap - snap_.freeHeap) * 100u) / snap_.totalHeap)
            : 0;
        snprintf(val, sizeof(val), "%luK free", static_cast<unsigned long>(snap_.freeHeap / 1024u));
        ui::drawKeyValueRow(p, t, card.x + 11, card.y + 11, card.w - 22, "Heap", val, t.ok);
        ui::drawProgressBar(p, t, {static_cast<int16_t>(card.x + 11), static_cast<int16_t>(card.y + 20),
                                   static_cast<int16_t>(card.w - 22), 4}, heapUsedPct, t.ok);

        // App0 partition is 3 MB (0x300000)
        const uint32_t appCap = 3u * 1024u * 1024u;
        const uint8_t appPct = static_cast<uint8_t>((snap_.sketchUsed * 100u) / appCap);
        snprintf(val, sizeof(val), "%luK / 3M", static_cast<unsigned long>(snap_.sketchUsed / 1024u));
        ui::drawKeyValueRow(p, t, card.x + 11, card.y + 34, card.w - 22, "App0", val, t.accentBright);
        ui::drawProgressBar(p, t, {static_cast<int16_t>(card.x + 11), static_cast<int16_t>(card.y + 43),
                                   static_cast<int16_t>(card.w - 22), 4}, appPct, t.accentBright);

        snprintf(val, sizeof(val), "%luK · blk %luK",
                 static_cast<unsigned long>(snap_.minFreeHeap / 1024u),
                 static_cast<unsigned long>(snap_.maxAllocBlock / 1024u));
        ui::drawKeyValueRow(p, t, card.x + 11, card.y + 58, card.w - 22, "Min / Max", val, t.textSecondary);
        return;
    }

    // Tab 2: Hardware probe status rows
    snprintf(val, sizeof(val), hw.tca8418 ? "OK · 0x34" : "MISSING");
    ui::drawKeyValueRow(p, t, card.x + 11, card.y + 15, card.w - 22, "TCA8418 KB", val,
                        hw.tca8418 ? t.ok : t.danger);

    snprintf(val, sizeof(val), hw.bmi270 ? "OK · ID %02X" : "MISSING", hw.bmi270ChipId);
    ui::drawKeyValueRow(p, t, card.x + 11, card.y + 32, card.w - 22, "BMI270 IMU", val,
                        hw.bmi270 ? t.ok : t.warn);

    snprintf(val, sizeof(val), hw.es8311 ? "OK · ID %02X" : "MISSING", hw.es8311ChipId);
    ui::drawKeyValueRow(p, t, card.x + 11, card.y + 49, card.w - 22, "ES8311 Audio", val,
                        hw.es8311 ? t.ok : t.warn);

    snprintf(val, sizeof(val), snap_.psramSize ? "%lu KB" : "None (S3FN8)",
             static_cast<unsigned long>(snap_.psramSize / 1024u));
    ui::drawKeyValueRow(p, t, card.x + 11, card.y + 64, card.w - 22, "PSRAM", val, t.textDim);
}

const ui::KeyHint* SystemInfoModule::footerHints(size_t& outCount) const {
    static constexpr ui::KeyHint kHints[] = {{"1-3", "Tab"}, {"Tab", "Next"}, {"Esc", "Back"}};
    outCount = 3;
    return kHints;
}

} // namespace krax
