#include "KeyTesterModule.hpp"
#include "ui/Layout.hpp"
#include <cstdio>

namespace krax {

static void formatKeyHero(const KeyEvent& ev, char* out, size_t n) {
    if (ev.rawByte == 0xFE) {
        snprintf(out, n, "G0");
        return;
    }
    if (ev.row == 0 && ev.col == 13 && ev.code == KeyCode::Back) {
        snprintf(out, n, "BS");
        return;
    }
    switch (ev.code) {
        case KeyCode::Char:     snprintf(out, n, "%c", ev.ch); break;
        case KeyCode::Up:       snprintf(out, n, "↑"); break;
        case KeyCode::Down:     snprintf(out, n, "↓"); break;
        case KeyCode::Left:     snprintf(out, n, "←"); break;
        case KeyCode::Right:    snprintf(out, n, "→"); break;
        case KeyCode::Enter:    snprintf(out, n, "Ent"); break;
        case KeyCode::Back:     snprintf(out, n, "Esc"); break;
        case KeyCode::Delete:   snprintf(out, n, "Del"); break;
        case KeyCode::Tab:      snprintf(out, n, "Tab"); break;
        case KeyCode::Space:    snprintf(out, n, "Spc"); break;
        case KeyCode::Function: snprintf(out, n, "F%u", ev.extra); break;
        case KeyCode::RawOnly:  snprintf(out, n, "MOD"); break;
        default:                snprintf(out, n, "?"); break;
    }
}

void KeyTesterModule::onEnter(AppContext& ctx) {
    hasEvent_ = false;
    eventCount_ = 0;
    last_ = KeyEvent{};
    ctx.requestDirty(Dirty::Content | Dirty::Footer);
}

ModuleResult KeyTesterModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    // Exit only on explicit Esc (Fn+`) or BtnG0 so Backspace can be tested safely
    if (ev.type == KeyEventType::Press && ev.code == KeyCode::Back) {
        const bool isG0 = (ev.rawByte == 0xFE);
        const bool isEsc = (ev.row == 0 && ev.col == 0);
        if (isG0 || isEsc) {
            return ModuleResult::Exit;
        }
    }

    last_ = ev;
    hasEvent_ = true;
    ++eventCount_;
    ctx.requestDirty(Dirty::Content);
    return ModuleResult::Stay;
}

void KeyTesterModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);
    const uint8_t mods = ctx.hal.keyboard.modifiers();

    // Borderless tonal modifier pills across top
    struct ModPill { const char* name; uint8_t mask; };
    static constexpr ModPill kMods[] = {
        {"FN", KeyMod::Fn}, {"SHF", KeyMod::Shift}, {"CTR", KeyMod::Ctrl},
        {"OPT", KeyMod::Opt}, {"ALT", KeyMod::Alt}, {"CAP", KeyMod::Caps},
    };
    int16_t px = 8;
    const int16_t py = static_cast<int16_t>(ui::Layout::kContentY + 6);
    for (const auto& m : kMods) {
        const bool on = (mods & m.mask) != 0;
        const int16_t pw = 34;
        p.fillRoundRect(px, py, pw, 15, 4, on ? t.accent : t.surface);
        p.drawTextMidCentered(m.name, static_cast<int16_t>(px + pw / 2), static_cast<int16_t>(py + 7),
                              on ? t.onAccent : t.textDim, ui::FontRole::Micro);
        px = static_cast<int16_t>(px + pw + 4);
    }

    // Clean borderless hero inspector card
    const ui::Rect card{8, static_cast<int16_t>(ui::Layout::kContentY + 26), ui::Layout::kW - 16, 72};
    ui::drawCard(p, t, card, false, 8);

    if (!hasEvent_) {
        p.drawTextMidCentered("Press any key", card.midX(), static_cast<int16_t>(card.y + 28),
                              t.textSecondary, ui::FontRole::Title);
        p.drawTextMidCentered("TCA8418 I2C · 0x34", card.midX(), static_cast<int16_t>(card.y + 47),
                              t.textDim, ui::FontRole::Mono);
        return;
    }

    const char* evName = last_.type == KeyEventType::Press ? "DOWN"
                       : (last_.type == KeyEventType::Repeat ? "RPT" : "UP");
    ui::drawBadge(p, t, static_cast<int16_t>(card.right() - 10), static_cast<int16_t>(card.y + 13), evName,
                  last_.type == KeyEventType::Release ? t.textSecondary : t.accentBright, t.accentSoft);

    char hero[16];
    formatKeyHero(last_, hero, sizeof(hero));
    p.drawTextMidCentered(hero, card.midX(), static_cast<int16_t>(card.y + 29),
                          t.textPrimary, ui::FontRole::Hero);

    p.drawHLine(static_cast<int16_t>(card.x + 10), static_cast<int16_t>(card.y + 50),
                static_cast<int16_t>(card.w - 20), t.divider);

    char meta[48];
    if (last_.row == 0xFF) {
        snprintf(meta, sizeof(meta), "0x%02X · GPIO0 · #%lu · ovf %lu",
                 last_.rawByte,
                 static_cast<unsigned long>(eventCount_),
                 static_cast<unsigned long>(ctx.hal.keyboard.overflowCount()));
    } else {
        snprintf(meta, sizeof(meta), "0x%02X · R%uC%u · #%lu · ovf %lu",
                 last_.rawByte, last_.row, last_.col,
                 static_cast<unsigned long>(eventCount_),
                 static_cast<unsigned long>(ctx.hal.keyboard.overflowCount()));
    }
    p.drawTextMidCentered(meta, card.midX(), static_cast<int16_t>(card.y + 61),
                          t.textSecondary, ui::FontRole::Mono);
}

const ui::KeyHint* KeyTesterModule::footerHints(size_t& outCount) const {
    static constexpr ui::KeyHint kHints[] = {{"Fn+`", "Exit"}, {"G0", "Exit"}};
    outCount = 2;
    return kHints;
}

} // namespace krax
