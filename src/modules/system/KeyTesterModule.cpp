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

    // Modifier pills across top (y = 20..33)
    const int16_t py = static_cast<int16_t>(ui::Layout::kContentY + 4);
    if (p.intersects(py, 13)) {
        struct ModPill { const char* name; uint8_t mask; };
        static constexpr ModPill kMods[] = {
            {"FN", KeyMod::Fn}, {"SHF", KeyMod::Shift}, {"CTR", KeyMod::Ctrl},
            {"OPT", KeyMod::Opt}, {"ALT", KeyMod::Alt}, {"CAP", KeyMod::Caps},
        };
        int16_t px = 8;
        for (const auto& m : kMods) {
            const bool on = (mods & m.mask) != 0;
            const int16_t pw = 34;
            p.fillRoundRect(px, py, pw, 13, 3, on ? t.accent : t.surface);
            p.drawTextMidCentered(m.name, static_cast<int16_t>(px + pw / 2), static_cast<int16_t>(py + 6),
                                  on ? t.onAccent : t.textDim, ui::FontRole::Micro);
            px = static_cast<int16_t>(px + pw + 4);
        }
    }

    // Live miniature 4x14 Cardputer keyboard matrix visualizer (y = 37..67)
    const int16_t matX = 8;
    const int16_t matY = static_cast<int16_t>(ui::Layout::kContentY + 21);
    const int16_t kw = 14;
    const int16_t kh = 6;
    const int16_t gx = 16;
    const int16_t gy = 8;
    const bool keyDown = hasEvent_ && last_.type != KeyEventType::Release && last_.row < 4 && last_.col < 14;
    for (uint8_t r = 0; r < 4; ++r) {
        const int16_t ky = static_cast<int16_t>(matY + r * gy);
        if (!p.intersects(ky, kh)) continue;
        for (uint8_t c = 0; c < 14; ++c) {
            const bool active = hasEvent_ && last_.row == r && last_.col == c;
            const uint16_t col = active ? (keyDown ? t.accent : t.accentBright) : t.surface;
            p.fillRoundRect(static_cast<int16_t>(matX + c * gx), ky, kw, kh, 2, col);
        }
    }

    // Compact live telemetry readout below keyboard matrix (y = 72..118)
    const ui::Rect card{6, static_cast<int16_t>(ui::Layout::kContentY + 56), ui::Layout::kW - 12, 44};
    if (!p.intersects(card.y, card.h)) return;
    ui::drawCard(p, t, card);

    if (!hasEvent_) {
        p.drawTextMidCentered("Press any key", card.midX(), static_cast<int16_t>(card.y + 15),
                              t.textPrimary, ui::FontRole::Title);
        p.drawTextMidCentered("TCA8418 matrix · 0x34", card.midX(), static_cast<int16_t>(card.y + 31),
                              t.textDim, ui::FontRole::Mono);
        return;
    }

    const int16_t hx = static_cast<int16_t>(card.x + 7);
    const int16_t hy = static_cast<int16_t>(card.y + 7);
    const int16_t hcx = static_cast<int16_t>(hx + 24);
    const int16_t hcy = static_cast<int16_t>(hy + 15);
    p.fillRoundRect(hx, hy, 48, 30, 6, t.accent);
    // Draw crisp vector arrows because kFontHeading omits U+2190..U+2193 glyphs.
    if (last_.code == KeyCode::Up) {
        p.fillTriangle(hcx, static_cast<int16_t>(hcy - 7), static_cast<int16_t>(hcx - 7), static_cast<int16_t>(hcy + 5), static_cast<int16_t>(hcx + 7), static_cast<int16_t>(hcy + 5), t.onAccent);
    } else if (last_.code == KeyCode::Down) {
        p.fillTriangle(hcx, static_cast<int16_t>(hcy + 7), static_cast<int16_t>(hcx - 7), static_cast<int16_t>(hcy - 5), static_cast<int16_t>(hcx + 7), static_cast<int16_t>(hcy - 5), t.onAccent);
    } else if (last_.code == KeyCode::Left) {
        p.fillTriangle(static_cast<int16_t>(hcx - 7), hcy, static_cast<int16_t>(hcx + 5), static_cast<int16_t>(hcy - 7), static_cast<int16_t>(hcx + 5), static_cast<int16_t>(hcy + 7), t.onAccent);
    } else if (last_.code == KeyCode::Right) {
        p.fillTriangle(static_cast<int16_t>(hcx + 7), hcy, static_cast<int16_t>(hcx - 5), static_cast<int16_t>(hcy - 7), static_cast<int16_t>(hcx - 5), static_cast<int16_t>(hcy + 7), t.onAccent);
    } else {
        char hero[16];
        formatKeyHero(last_, hero, sizeof(hero));
        p.drawTextMidCentered(hero, hcx, hcy, t.onAccent, ui::FontRole::Heading);
    }

    const char* evName = last_.type == KeyEventType::Press ? "DOWN"
                       : (last_.type == KeyEventType::Repeat ? "RPT" : "UP");
    ui::drawBadge(p, t, static_cast<int16_t>(card.right() - 8), static_cast<int16_t>(card.y + 14), evName,
                  last_.type == KeyEventType::Release ? t.textSecondary : t.accentBright, t.accentSoft);

    char posBuf[24];
    if (last_.row == 0xFF) snprintf(posBuf, sizeof(posBuf), "GPIO0 · 0x%02X", last_.rawByte);
    else snprintf(posBuf, sizeof(posBuf), "R%u C%u · 0x%02X", last_.row, last_.col, last_.rawByte);
    p.drawTextMidLeft(posBuf, static_cast<int16_t>(card.x + 63), static_cast<int16_t>(card.y + 14),
                      t.textPrimary, ui::FontRole::Mono);

    char statBuf[32];
    snprintf(statBuf, sizeof(statBuf), "Events #%lu · ovf %lu",
             static_cast<unsigned long>(eventCount_),
             static_cast<unsigned long>(ctx.hal.keyboard.overflowCount()));
    p.drawTextMidLeft(statBuf, static_cast<int16_t>(card.x + 63), static_cast<int16_t>(card.y + 30),
                      t.textSecondary, ui::FontRole::Micro);
}

const ui::KeyHint* KeyTesterModule::footerHints(size_t& outCount) const {
    static constexpr ui::KeyHint kHints[] = {{"Fn+`", "Exit"}, {"G0", "Exit"}};
    outCount = 2;
    return kHints;
}

} // namespace krax
