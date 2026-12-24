#include "RemoteModule.hpp"
#include <Arduino.h>
#include <cstdio>

namespace krax {

using ui::FontRole;
using State = remote::HackShow::State;

void RemoteModule::openShow(AppContext& ctx) {
    if (linkingBt_) {
        ctx.showToastTone("Finish BT pairing first", ToastTone::Warn);
        return;
    }
    localShow_ = phase_ == Phase::ModeSelect;
    show_ = {};
    phase_ = Phase::Hack;
    ctx.requestDirty(Dirty::All);
}

void RemoteModule::showInput(AppContext& ctx, const KeyEvent& ev) {
    if (ev.type != KeyEventType::Press) return;
    const auto now = millis();
    const bool menu = show_.state == State::Menu;
    const bool digit = ev.code == KeyCode::Char && ev.ch >= '1' && ev.ch <= '4';
    char signal = 0;
    if (ev.isBack()) {
        if (menu) phase_ = localShow_ ? Phase::ModeSelect : Phase::Panel;
        else {
            show_.state = State::Menu;
            signal = '0';
        }
    } else if (menu && ev.code == KeyCode::Tab && !localShow_) {
        show_.browser = !show_.browser;
    } else if (menu && (ev.isUp() || ev.isDown() || ev.isLeft() || ev.isRight())) {
        const int offset = ev.isUp() || ev.isDown() ? 2 : ev.isLeft() ? 3 : 1;
        show_.scene = (show_.scene + offset) % 4;
    } else if (digit || (ev.isSelect() && (menu || show_.state == State::Done))) {
        show_.play(digit ? ev.ch - '1' : show_.scene, now);
        signal = '1' + show_.scene;
    } else if (ev.isSelect()) {
        show_.pause(now);
        if (show_.state != State::Done) signal = '5';
    } else return;

    // One digit per explicit action. Never send text, Enter, or system shortcuts.
    if (show_.browser && signal && !ctx.hal.hid.sendChar(signal)) {
        ctx.hal.hid.releaseAll();
        show_ = {};
        ctx.showToastTone("PC unavailable", ToastTone::Warn);
    }
    ctx.requestDirty(Dirty::All);
}

void RemoteModule::drawShow(AppContext& ctx, ui::BandPainter& p) const {
    const auto scene = show_.scene;
    const auto frame = show_.elapsed / 70;
    const auto pct = show_.percent();
    constexpr uint16_t colors[] = {
        ui::rgb565(81, 255, 159), ui::rgb565(44, 236, 201),
        ui::rgb565(255, 192, 87), ui::rgb565(106, 192, 255)
    };
    constexpr auto dark = ui::rgb565(4, 12, 14);
    constexpr auto dim = ui::rgb565(35, 67, 63);
    constexpr auto white = ui::rgb565(219, 246, 239);
    const auto color = colors[scene];
    p.fillRect(ui::Layout::kContent, dark);
    if (show_.state == State::Menu) {
        p.drawTextMidLeft("HACK  /  FX", 8, 27, white, FontRole::Title);
        p.drawTextMidRight(show_.browser ? "Focus hack.html" : "On this screen",232,27,
                           show_.browser ? colors[2] : colors[0],FontRole::Micro);
        for (int i = 0; i < 4; ++i) {
            const int x = 6 + (i%2)*116, y = 39 + (i/2)*41;
            const bool sel = i == scene;
            p.fillRoundRect(x,y,112,37,5,sel ? colors[i] : ui::rgb565(16,31,34));
            const char n[] = {'0',char('1'+i),0};
            p.drawTextMidLeft(n,x+7,y+18,sel ? dark : colors[i],FontRole::Mono);
            p.drawTextMidLeft(remote::HackShow::names[i],x+24,y+18,sel ? dark : white,FontRole::Title);
        }
        return;
    }
    char str[48];
    p.drawTextMidLeft(remote::HackShow::names[scene],8,27,color,FontRole::Title);
    snprintf(str,sizeof(str),"%s  %03u%%",show_.state == State::Paused ? "PAUSED" : "FX",unsigned(pct));
    p.drawTextMidRight(str,232,27,white,FontRole::Mono);
    p.fillRoundRect(8,112,224,4,2,dim);
    if (pct) p.fillRect(8,112,224*pct/100,4,color);

    if (show_.state == State::Done) {
        constexpr const char* result[] = {"HACKED", "WAKE UP", "UNLOCKED", "ONLINE"};
        p.drawTextMidCentered(result[scene],120,59,color,FontRole::Hero);
        p.drawTextMidCentered("JUST A PRANK  /  ALL CLEAR",120,91,white,FontRole::Mono);
    } else if (scene == 0) {
        for (int i = 0; i < 5; ++i) {
            const int line = int(pct) - 3 + i;
            if (line < 1) continue;
            snprintf(str,sizeof(str),"> HACKED  [%03d/100]   NODE %02X   OK",line,(line*37)&255);
            p.drawTextMidLeft(str,10,43+14*i,i == 4 ? white : color,FontRole::Mono);
        }
    } else if (scene == 1) {
        for (int i = 0; i < 6; ++i) {
            const int y = 42+i*12;
            if (!p.intersects(y-6,12)) continue;
            for (int j = 0; j < 31; ++j) {
                const auto n = frame*(1+j%3)+j*13;
                const int trail = (n+9-i)%9;
                if (trail >= 6) continue;
                str[0] = "01ABCDEF789XYZ"[(n/3+i*31+j*19)%14];
                str[1] = 0;
                p.drawTextMidLeft(str,11+j*7,y,trail == 0 ? white : trail < 3 ? color : dim,FontRole::Mono);
            }
        }
    } else if (scene == 2) {
        for (int i = 0; i < 6; ++i) {
            const bool fixed = pct >= (i+1)*15;
            const int x = 13+36*i;
            p.fillRoundRect(x,47,32,49,5,fixed ? color : dim);
            str[0] = fixed ? "KRAXFW"[i] : char('0'+(frame+i*7)%10);
            str[1] = 0;
            p.drawTextMidCentered(str,x+16,71,fixed ? dark : white,FontRole::Hero);
        }
    } else {
        for (int i = 0; i < 55; ++i) {
            const auto v = (i*37 + frame*13) % 29;
            const int h = 2 + (v*v + i*11 + frame) % 29;
            p.fillRect(10+i*4,72-h,2,h*2,i*100 < pct*55 ? color : dim);
        }
    }
}

} // namespace krax
