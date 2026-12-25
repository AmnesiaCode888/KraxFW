#include "core/NavModel.hpp"
#include "core/DeviceClassifier.hpp"
#include "core/FinderModel.hpp"
#include "core/SignalMap.hpp"
#include "core/LanModel.hpp"
#include "core/HomeModel.hpp"
#include "core/HwReq.hpp"
#include "core/IrModel.hpp"
#include "core/Config.hpp"
#include "core/PowerMath.hpp"
#include "core/RingBuffer.hpp"
#include "core/WifiModel.hpp"
#include "core/RemoteModel.hpp"
#include "core/HackShow.hpp"
#include "core/JsonMini.hpp"
#include "core/WifiDeauthFrame.hpp"
#include "core/ProbeRequestParser.hpp"
#include "core/ProbeTable.hpp"
#include "vm/KbcFormat.hpp"
#include <cassert>
#include <cstring>
#include <initializer_list>
#include <cstdint>
#include <cstdio>

using namespace krax;

static void testWifiDeauthFrame() {
    const uint8_t bssid[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
    const uint8_t client[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    uint8_t frame[26]{};
    assert(wifi::buildDeauth(frame, sizeof(frame), bssid, client, 0x123, 7) == 26);
    assert(frame[0] == 0xC0 && frame[1] == 0);
    assert(memcmp(frame + 4, client, 6) == 0);
    assert(memcmp(frame + 10, bssid, 6) == 0);
    assert(memcmp(frame + 16, bssid, 6) == 0);
    assert(frame[22] == 0x30 && frame[23] == 0x23);
    assert(frame[24] == 7 && frame[25] == 0);
    assert(wifi::buildDeauth(frame, 25, bssid, client, 0, 7) == 0);
}

static void testProbeSniffer() {
    uint8_t frame[64]{};
    frame[0] = 0x40; frame[1] = 0x00;
    for (uint8_t i = 0; i < 6; ++i) frame[10 + i] = static_cast<uint8_t>(0x10 + i);
    // SSID tag + "Lab"
    frame[24] = 0; frame[25] = 3;
    frame[26] = 'L'; frame[27] = 'a'; frame[28] = 'b';
    probe::Frame out{};
    assert(probe::parseProbeRequest(frame, 29, -60, out));
    assert(out.hasSsid && strcmp(out.ssid, "Lab") == 0);
    assert(out.mac[0] == 0x10 && out.rssi == -60);

    // Truncated SSID must be rejected, non-probe frame ignored.
    assert(!probe::parseProbeRequest(frame, 27, -60, out));
    frame[0] = 0x80;
    assert(!probe::parseProbeRequest(frame, 29, -60, out));
    frame[0] = 0x40;
    assert(!probe::parseProbeRequest(frame, 20, -60, out));

    probe::ProbeTable table;
    table.clear();
    assert(table.add(out, 100));
    assert(table.count() == 1 && table.dropped() == 0);
    // Same MAC, second SSID and repeated packet aggregate into one device.
    out.ssid[0] = 'O'; out.ssid[1] = 'f'; out.ssid[2] = 'f'; out.ssid[3] = '\0';
    assert(table.add(out, 200));
    assert(table.count() == 1);
    const auto* d = table.at(0);
    assert(d && d->packets == 2 && d->ssidCount == 2);
    // Bounded capacity: 17th MAC is dropped, never overflows.
    for (uint8_t i = 0; i < 20; ++i) {
        out.mac[0] = static_cast<uint8_t>(0x20 + i);
        table.add(out, 300 + i);
    }
    assert(table.count() == probe::ProbeTable::kMaxDevices);
    assert(table.dropped() == 3);
}

static void testRingBuffer() {
    RingBuffer<uint16_t, 4> rb; // usable capacity = 3
    assert(rb.empty());
    assert(rb.capacity() == 3);

    assert(rb.push(10));
    assert(rb.push(20));
    assert(rb.push(30));
    assert(rb.full());
    assert(!rb.push(40));
    assert(rb.dropped() == 1);

    uint16_t v = 0;
    assert(rb.pop(v) && v == 10);
    assert(rb.pop(v) && v == 20);
    assert(rb.push(50));
    assert(rb.pop(v) && v == 30);
    assert(rb.pop(v) && v == 50);
    assert(rb.empty());

    rb.pushOverwrite(1);
    rb.pushOverwrite(2);
    rb.pushOverwrite(3);
    rb.pushOverwrite(4); // drops 1
    assert(rb.pop(v) && v == 2);
}

static void testPowerMath() {
    assert(power_math::mvToPercent(3000) == 0);
    assert(power_math::mvToPercent(3270) == 0);
    assert(power_math::mvToPercent(3800) == 50);
    assert(power_math::mvToPercent(4200) == 100);
    assert(power_math::mvToPercent(4350) == 100);

    // Monotonicity across whole LiPo curve
    uint8_t prev = 0;
    for (uint16_t mv = 3200; mv <= 4250; mv += 10) {
        const uint8_t pct = power_math::mvToPercent(mv);
        assert(pct >= prev);
        prev = pct;
    }

    const uint16_t samples[] = {1000, 3800, 3805, 3795, 3800, 5000};
    const uint16_t tm = power_math::trimmedMean(samples, 6);
    assert(tm == 3800);

    power_math::EmaFilter<3> ema;
    assert(ema.update(3800) == 3800);
    const uint16_t next = ema.update(4000);
    assert(next > 3800 && next < 4000);

    assert(power_math::estimatePowerState(4190, 0, 1) == PowerState::UsbOrFull);
    assert(power_math::estimatePowerState(3850, 25, 5) == PowerState::Charging);
    assert(power_math::estimatePowerState(3850, -15, 5) == PowerState::Discharging);
}

static void testNavModel() {
    ListWindow w{};
    w.configure(6, 3);
    assert(w.selected == 0 && w.scrollOffset == 0);

    assert(w.move(1));  // 1
    assert(w.move(1));  // 2
    assert(w.scrollOffset == 0);
    assert(w.move(1));  // 3 -> scroll becomes 1
    assert(w.selected == 3 && w.scrollOffset == 1);
    assert(w.move(1));  // 4 -> scroll 2
    assert(w.move(1));  // 5 -> scroll 3
    assert(w.move(1));  // wrap -> 0, scroll 0
    assert(w.selected == 0 && w.scrollOffset == 0);

    NavStack<4> stack;
    assert(stack.push({ScreenKind::Home, 0, 0}));
    assert(stack.push({ScreenKind::Category, 6, 1}));
    assert(stack.depth() == 2);
    NavEntry e{};
    assert(stack.pop(e) && e.kind == ScreenKind::Category && e.index == 6);
    assert(stack.depth() == 1);

    // 2x2 GridNav (Home Bento)
    GridNav g2;
    g2.configure(2, 4, 0);
    assert(g2.move(1, 0) && g2.selected == 1);
    assert(g2.move(0, 1) && g2.selected == 3);
    assert(g2.move(1, 0) && g2.selected == 0);   // horizontal wrap
    assert(g2.move(0, -1) && g2.selected == 2);  // vertical wrap up
    assert(g2.move(0, 1) && g2.selected == 0);   // vertical wrap down

    // 4x2 GridNav (Remote Action Deck)
    GridNav g4;
    g4.configure(4, 8, 6);
    assert(g4.move(0, 1) && g4.selected == 2);
    assert(g4.move(0, -1) && g4.selected == 6);
    assert(g4.select(7) && g4.selected == 7);
    assert(!g4.select(7));
    assert(g4.move(1, 0) && g4.selected == 0);
    assert(g4.move(-1, 0) && g4.selected == 7);
}

static void testHome() {
    HomeModel h;
    assert(h.style() == 0 && !h.expanded() && h.selected() == 0 && h.scrollOffset() == 0 && !h.due(500));
    // Scroll down through all 6 items in Krax list (5 visible rows)
    for (int i = 1; i < 6; ++i) {
        assert(!h.input({KeyCode::Down}, 500 + i));
        assert(h.selected() == i);
        h.take(500 + i, false);
    }
    assert(h.scrollOffset() == 1); // 6th item scrolled into view
    // Down past last item reveals the balanced 2x3 grid
    assert(!h.input({KeyCode::Down}, 520) && h.expanded());
    assert(!h.input({KeyCode::Down, KeyEventType::Repeat}, 521));
    uint8_t edge = 0;
    for (unsigned i = 1; i <= 7; ++i) {
        auto t = 520 + i * 16;
        assert(h.due(t));
        auto c = h.take(t, false);
        assert(!c.selectionOnly && c.from == edge && c.to > edge);
        edge = c.to;
    }
    assert(edge == 106 && !h.due(10000));
    // Back returns to Krax list; direct '6' opens Add-ons
    h.input({KeyCode::Back}, 10010);
    assert(!h.expanded());
    assert(h.input({KeyCode::Char, KeyEventType::Press, '6'}, 10020));
    assert(kCategories[h.selected()].id == Category::Addons);

    // Cycle all 4 interface styles and verify scrolling
    for (uint8_t s = 0; s < HomeModel::kStyleCount; ++s) {
        h.setStyle(s);
        assert(h.style() == s && !h.expanded());
        h.restore(0);
        assert(h.scrollOffset() == 0);
        if (s == 3) {
            // Orbit: Down opens scrollable drawer list
            assert(!h.input({KeyCode::Down}, 20000) && h.expanded());
            h.input({KeyCode::Back}, 20010);
            assert(!h.expanded());
        } else {
            // Scroll to item 5 and ensure scroll offset advances
            for (int i = 0; i < 5; ++i) h.input({KeyCode::Down}, 20000 + i);
            assert(h.selected() == 5 && h.scrollOffset() >= 1);
        }
    }

    // Config validation & Schema 4 homeStyle bounds
    AppConfig config;
    config.themeIndex = 5;
    config.homeStyle = 3;
    config.sanitize();
    assert(config.themeIndex == 5 && config.homeStyle == 3 && config.version == 4);
    config.themeIndex = AppConfig::kThemeCount;
    config.homeStyle = 99;
    config.sanitize();
    assert(config.themeIndex == 0 && config.homeStyle == 0);
    assert(sizeof(AppConfig) == 20);

    // Hardware specs populated for every add-on/onboard requirement
    for (size_t i = 0; i < sizeof(kHwSpecs) / sizeof(kHwSpecs[0]); ++i) {
        const auto& spec = kHwSpecs[i];
        assert(spec.title && spec.title[0] && spec.component && spec.component[0]);
        assert(spec.busPins && spec.busPins[0] && spec.missingHint && spec.missingHint[0]);
    }
}

static void testWifi() {
    assert(wifi::elapsed(99, 102) == 0);
    assert(wifi::elapsed(10, 0xfffffffau) == 16);
    assert(wifi::elapsed(12200, 200) == 12000);
    wifi::ChannelMap map;
    map.add(0);
    map.add(14);
    assert(map.total == 0 && map.suggestion() == 0);
    for (int i = 0; i < 300; ++i) map.add(1);
    map.add(11);
    assert(map.highest == 300 && map.total == 301 && map.suggestion() == 6);
    map.add(5);
    assert(map.suggestion() == 6);
    map.add(6);
    assert(map.suggestion() == 11);

    wifi::SignalHistory h;
    assert(h.latest() == h.gap);
    h.push(-38);
    h.push(h.gap);
    assert(h.latest() == h.gap && h.peak == -38);
    for (int i = 0; i < h.capacity; ++i) h.push(static_cast<int8_t>(-50 - i));
    assert(h.size == 28 && h.samples[0] == -50 && h.latest() == -77 && h.peak == -38);
    h = {};
    assert(!h.size && h.peak == h.gap);
    char buf[16];
    wifi::formatPower(buf, sizeof(buf), -1);
    assert(strcmp(buf, "-0.25 dBm") == 0);
    wifi::formatPower(buf, sizeof(buf), 78);
    assert(strcmp(buf, "19.50 dBm") == 0);
}

static void testRemote() {
    using namespace remote;
    AppConfig cfg;
    cfg.remoteProfile = cfg.pointerSpeed = 255;
    cfg.sanitize();
    assert(cfg.remoteProfile == 0 && cfg.pointerSpeed == 1);

    uint8_t expected = 0;
    for (auto page : {Page::Media, Page::Slides, Page::Web, Page::Edit, Page::Desktop}) {
        for (uint8_t i = 0; i < 8; ++i) {
            const auto id = actionId(page, i, cfg);
            ++expected;
            assert(id == expected);
            for (int os = 0; os < 3; ++os) {
                const auto k = lookup(id).shortcut(os);
                assert(k.label && k.label[0] && (k.key || k.mods));
            }
        }
    }
    assert(expected == 40);
    for (int i = 0; i < 8; ++i) {
        assert(actionId(Page::Pc, i, cfg) == 0);
        assert(actionId(Page::Companion, i, cfg) == 0);
        for (int os = 0; os < 3; ++os) {
            const auto shortcut = nativeTools[i].shortcut(os);
            assert(shortcut.label && (shortcut.key || shortcut.mods));
            assert(shortcut.key != 0x28); // No Enter
            assert(shortcut.mods != deskMods);
            if (i == 7) assert(shortcut.key == 0x2c && shortcut.mods == (os == 1 ? ctrl : gui));
        }
        const auto k = pcTools[i].pc;
        if (i == 4) assert(k.mods == (ctrl | shift) && k.key == 0x29);
        else if (i == 7) assert(!k.mods && !k.key);
        else assert(k.mods == deskMods && k.key == 0x1e + i);
    }
    assert(actionId(Page::Hub, 1, cfg) == 0 && actionId(Page::Classic, 3, cfg) == 0);
    assert(hubPages[7] == Page::Hack);
    for (int i = 0; i < 8; ++i) {
        assert(actionId(Page::Hack, i, cfg) == 0);
        const auto& tool = hackTools[i];
        assert(tool.name && tool.name[0] && tool.label && tool.label[0]);
        if (i == 7) {
            assert(!tool.cmd && !tool.fullscreen);
        } else {
            assert(tool.cmd && tool.cmd[0]);
            size_t len = 0;
            for (; tool.cmd[len]; ++len) {
                assert(static_cast<unsigned char>(tool.cmd[len]) >= 32 &&
                       static_cast<unsigned char>(tool.cmd[len]) <= 126);
            }
            assert(len < 259); // Fits Windows Win+R Run dialog limit
        }
    }
    for (int i = 0; i < 8; ++i) {
        assert(actionId(Page::Prank, i, cfg) == 0);
        const auto& tool = prankTools[i];
        assert(tool.name && tool.name[0] && tool.label && tool.label[0]);
        if (i == 7) {
            assert(!tool.cmd && !tool.fullscreen);
        } else {
            assert(tool.cmd && tool.cmd[0]);
            size_t len = 0;
            for (; tool.cmd[len]; ++len) {
                assert(static_cast<unsigned char>(tool.cmd[len]) >= 32 &&
                       static_cast<unsigned char>(tool.cmd[len]) <= 126);
            }
            assert(len < 259);
        }
    }
    assert(actionId(Page::Desktop, 8, cfg) == 0);
    assert(lookup(actionId(Page::Media, 0, cfg)).pc.key == 0xcd);
    const auto copy = lookup(actionId(Page::Edit, 0, cfg));
    assert(copy.shortcut(1).mods == gui && copy.shortcut(2).mods == ctrl);
    assert(togglePin(cfg, 0) == Pin::Invalid);
    cfg.favorites[0] = 255;
    assert(!actionId(Page::Favorites, 0, cfg));
    for (int i = 1; i <= 8; ++i) assert(togglePin(cfg, i) == Pin::Added);
    assert(togglePin(cfg, 9) == Pin::Full);
    assert(togglePin(cfg, 2) == Pin::Removed && !pinned(cfg, 2));
    assert(actionId(Page::Favorites, 2, cfg) == 3);
    assert(togglePin(cfg, 40) == Pin::Added && actionId(Page::Favorites, 1, cfg) == 40);

    Motion mouse;
    const auto start = 0xffffffc0u;
    assert(mouse.input({KeyCode::Char, KeyEventType::Press, 'W'}, start));
    assert(mouse.y == -1 && !mouse.due(start + 129) && mouse.due(start + 130));
    assert(mouse.step(0, start) == 1 && mouse.step(2, start + 905) == 27);
    mouse.input({KeyCode::Right}, start + 200);
    assert(mouse.x == 1 && mouse.y == -1);
    mouse.input({KeyCode::Up, KeyEventType::Release}, start + 205);
    assert(mouse.x == 1 && mouse.y == 0);
    mouse.input({KeyCode::Right, KeyEventType::Repeat}, start + 650);
    assert(mouse.due(start + 800));
    assert(!mouse.due(start + 1201) && mouse.x == 0);
    mouse.input({KeyCode::Right, KeyEventType::Repeat}, start + 1300);
    assert(!mouse.due(start + 1350));
}

static void testSignals() {
    HomeModel h;
    const KeyEvent five{KeyCode::Char, KeyEventType::Press, '5'};
    assert(h.input(five, 0) && kCategories[h.selected()].id == Category::Signals);
    assert(!h.input({KeyCode::Char, KeyEventType::Repeat, '5'}, 1));
    h.input({KeyCode::Right}, 2);
    assert(h.selected() == 5 && kCategories[h.selected()].id == Category::Addons);
    h.input({KeyCode::Right}, 2);
    assert(h.selected() == 0);
    h.restore(3);
    h.input({KeyCode::Down}, 3);
    h.input({KeyCode::Down}, 4);
    assert(!h.expanded() && h.selected() == 5);
    h.input({KeyCode::Down}, 5);
    assert(h.expanded() && h.selected() == 5);
    h.input({KeyCode::Up}, 6);
    assert(h.selected() == 3);
    assert(h.input(five, 7) && h.selected() == 4);
    assert(!h.input({KeyCode::Char, KeyEventType::Press, '7'}, 8));
    h.restore(4);
    assert(h.selected() == 4 && h.expanded());

    using namespace ir;
    Sweep s;
    assert(!s.due(123) && s.count() == 59);
    s.start(0xfffffff0u);
    assert(s.due(0xfffffff0u));
    for (int i = 0; i < s.count(); ++i) {
        const auto code = s.at(i);
        assert(s.running && s.sent == i);
        for (int j = 0; j < i; ++j) {
            assert(code.protocol != s.at(j).protocol || code.address != s.at(j).address);
        }
        size_t n = 0;
        uint32_t us = 0, bits = 0;
        assert(encode(code, false, [&](bool a, uint16_t x, bool b, uint16_t y) {
            assert(a != b && x && x < 32768 && y && y < 32768);
            if (code.protocol == Protocol::Sony) {
                if (n % 13 == 0) assert(x == 2400 && us == n / 13 * 45000);
                else if (x == 1200) bits |= 1u << (n % 13 - 1);
            } else if (code.protocol == Protocol::Rc5) {
                assert(x == 889 && y == 889);
                bits = (bits << 1) | static_cast<uint32_t>(b);
            } else {
                if (!n) assert(x == (code.protocol == Protocol::Samsung ? 4500 : 9000));
                else if (n <= 32 && y == 1690) bits |= 1u << (n - 1);
            }
            ++n;
            us += x + y;
        }));
        assert(n <= kMaxItems);
        if (i == 0) assert(n == 34 && bits == 0x67980707u);
        if (i == 1) assert(n == 34 && bits == 0x3AC5FB04u);
        if (i == 2) assert(n == 39 && bits == 0xAF);
        if (i == 3) assert(n == 34 && bits == 0x807FBF40u);
        if (i == 4) assert(n == 14 && bits == 0x300C);
        if (i == 5) assert(n == 34 && bits == 0xE31CDF00u);
        const uint32_t now = 0xfffffff0u + i * 200u;
        s.delivered(now);
        assert(!s.due(now + 89) && s.due(now + 90) == (i + 1 < s.count()));
    }
    assert(!s.running && s.sent == s.count());
    s.mode = Sweep::Mode::OffOnly;
    s.start(10);
    assert(s.sent == 0 && s.count() == 4 && s.at(1).command == 0xC5);
    s.mode = Sweep::Mode::Fallback;
    assert(s.count() == 4 && s.at(1).command == 8);
    assert(!encode({Protocol::Sony, 32, 0}, false, [](auto...){ assert(false); }));

    // Universal TV Burst: Vol+/Vol-/Mute/CH+/CH- cover Big 5 + Flipper tv.ir; Power/Mute never double-toggle.
    Burst b;
    b.start(1, 100, 2); // Vol + x2
    assert(b.count() == (sizeof(kAllVolUp) / sizeof(Code)) * 2);
    assert(b.at(0).protocol == Protocol::Samsung && b.at(0).command == 0x07);
    assert(b.at(1).protocol == Protocol::Nec && b.at(1).address == 0x04 && b.at(1).command == 0x02);
    assert(b.at(2).protocol == Protocol::Sony && b.at(2).command == 0x12);
    assert(b.at(4).protocol == Protocol::Rc5 && b.at(4).address == 0 && b.at(4).command == 0x10);
    b.start(0, 100, 2); // Power ignores repeat=2
    assert(b.count() == kTvCount + sizeof(kOtherPower) / sizeof(Code));
    b.start(3, 100, 2); // Mute ignores repeat=2
    assert(b.count() == sizeof(kAllMute) / sizeof(Code));
    b.start(6, 100, 2); // Discrete Off only (4 codes)
    assert(b.count() == 4);
    for (uint8_t k = 0; k < 8; ++k) {
        b.start(k, 0, 1);
        for (uint8_t i = 0; i < b.count(); ++i) {
            assert(encode(b.at(i), false, [](bool a, uint16_t x, bool b2, uint16_t y) {
                assert(a != b2 && x && y);
            }));
        }
    }
    // Opposite CH+ / CH- must not collide on Samsung or Sony.
    for (auto c : kAllChUp) {
        assert(!(c.protocol == Protocol::Samsung && c.address == 7 && c.command == 0x10));
        assert(!(c.protocol == Protocol::Sony && c.address == 1 && c.command == 0x11));
    }
    for (auto c : kAllChDown) {
        assert(!(c.protocol == Protocol::Samsung && c.address == 7 && c.command == 0x12));
        assert(!(c.protocol == Protocol::Sony && c.address == 1 && c.command == 0x10));
    }

    // Universal 6-device hub: TV, PROJ, A/C, AUD, LED, FAN.
    for (uint8_t k = 0; k < kDeviceKindCount; ++k) {
        const auto kind = static_cast<ir::DeviceKind>(k);
        assert(deviceProfileCount(kind) >= 2);
        for (uint8_t brand = 0; brand < deviceProfileCount(kind); ++brand) {
            assert(deviceBrandName(kind, brand) != nullptr);
            for (uint8_t slot = 0; slot < 8; ++slot) {
                const Code code = deviceSlotCode(kind, brand, slot);
                if (code.command == 0xFF) continue; // N/A slot
                size_t n = 0;
                assert(encode(code, false, [&](bool a, uint16_t x, bool b2, uint16_t y) {
                    assert(a != b2 && x && x < 32768 && y && y < 32768);
                    ++n;
                }));
                assert(n <= kMaxItems);
            }
        }
    }
    // Check exact item counts for new protocols: Sony15 (48), Coolix24 (50), Midea48 (50).
    {
        size_t n = 0;
        assert(encode(sony15(0x54, 0x15), false, [&](bool, uint16_t, bool, uint16_t) { ++n; }));
        assert(n == 48);
        n = 0;
        assert(encode(coolix(0xB27B, 0xE0), false, [&](bool, uint16_t, bool, uint16_t) { ++n; }));
        assert(n == 50);
        n = 0;
        assert(encode(midea(0xB2BF, 0x40), false, [&](bool, uint16_t, bool, uint16_t) { ++n; }));
        assert(n == 50);
    }
    DeviceBurst db;
    db.start(ir::DeviceKind::Projector, 0, 500);
    assert(db.running && db.total == 5 && db.due(500));
    db.delivered(500);
    assert(!db.due(554) && db.due(555));
}

static void testHackShow() {
    using Show = remote::HackShow;
    Show show;
    assert(show.state == Show::State::Menu && !show.browser);
    show.play(4, 0);
    assert(show.state == Show::State::Menu);
    for (uint8_t i = 0; i < 4; ++i) {
        const auto start = 0xfffffff0u;
        show.play(i, start);
        assert(show.scene == i && show.percent() == 0);
        assert(!show.update(start + 20));
        assert(show.update(start + 4000) && show.percent() == 50);
        show.pause(start + 4000);
        assert(!show.update(start + 12000) && show.percent() == 50);
        show.pause(start + 12000);
        assert(show.update(start + 16000) && show.percent() == 100);
        assert(show.state == Show::State::Done && !show.update(start + 20000));
    }
}

static void testDeviceFinderCore() {
    using namespace classifier;

    // 1. Apple Continuity AirPods Pro 2 (0x004C, type 0x07, model 0x1420)
    {
        const uint8_t mfg[] = {0x07, 0x19, 0x01, 0x14, 0x20};
        DeviceSignals s{};
        s.macValid = true;
        s.mac[0] = 0x5E; // random LAA MAC
        s.randomMac = true;
        s.hasMfg = true;
        s.mfgId = 0x004C;
        s.mfgData = mfg;
        s.mfgLen = sizeof(mfg);
        const auto id = classify(s);
        assert(id.kind == DeviceKind::Audio);
        assert(strcmp(id.vendor, "Apple") == 0);
        assert(strcmp(id.modelHint, "AirPods Pro 2") == 0);
        assert(strcmp(id.reason, "Apple 0x07") == 0);
        assert(id.confidence >= 90);
    }

    // 2. Apple AirTag / Find My (type 0x12)
    {
        const uint8_t mfg[] = {0x12, 0x19, 0x00};
        DeviceSignals s{};
        s.hasMfg = true;
        s.mfgId = 0x004C;
        s.mfgData = mfg;
        s.mfgLen = sizeof(mfg);
        const auto id = classify(s);
        assert(id.kind == DeviceKind::Tracker);
        assert(strcmp(id.modelHint, "AirTag / Find My") == 0);
    }

    // 3. Google Fast Pair UUID (0xFE2C)
    {
        const uint16_t uuids[] = {0xFE2C};
        DeviceSignals s{};
        s.svcUuids16 = uuids;
        s.svcUuidCount = 1;
        const auto id = classify(s);
        assert(id.kind == DeviceKind::Audio);
        assert(strcmp(id.vendor, "Google") == 0);
    }

    // 4. Wi-Fi LAN iPhone detected via TCP port 62078 even with randomized MAC
    {
        DeviceSignals s{};
        s.macValid = true;
        s.mac[0] = 0xDA; // LAA bit set
        s.portMask = LanPort::AppleMob;
        const auto id = classify(s);
        assert(id.kind == DeviceKind::Phone);
        assert(strcmp(id.vendor, "Apple") == 0);
        assert(strcmp(id.reason, "Port 62078") == 0);
    }

    // 5. Printer via mDNS IPP + HP OUI boosts confidence
    {
        DeviceSignals s{};
        s.macValid = true;
        s.mac[0] = 0x94; s.mac[1] = 0x57; s.mac[2] = 0xA5;
        s.mdnsMask = MdnsSvc::Ipp;
        const auto id = classify(s);
        assert(id.kind == DeviceKind::Printer);
        assert(strcmp(id.vendor, "HP") == 0);
        assert(id.confidence >= 90);
    }

    // 6. Camera via RTSP 554 + SSDP header parse
    {
        const char* ssdp =
            "HTTP/1.1 200 OK\r\n"
            "SERVER: Linux/3.10 UPnP/1.0 Hikvision/1.0\r\n"
            "ST: upnp:rootdevice\r\n\r\n";
        char srv[64]{};
        assert(lan::extractHeaderValue(ssdp, "SERVER", srv, sizeof(srv)));
        DeviceSignals s{};
        s.extraText = srv;
        s.portMask = LanPort::Rtsp;
        const auto id = classify(s);
        assert(id.kind == DeviceKind::Camera);
        assert(strcmp(id.vendor, "Hikvision") == 0);
    }

    // 7. Randomized MAC without extra signals stays Unknown with explicit LAA reason
    {
        DeviceSignals s{};
        s.macValid = true;
        s.mac[0] = 0x02; s.mac[1] = 0x03; s.mac[2] = 0x93; // LAA bit overrides Apple OUI
        const auto id = classify(s);
        assert(id.kind == DeviceKind::Unknown);
        assert(strcmp(id.reason, "MAC LAA/RND") == 0);
    }

    // 8. FinderTracker proximity math + Geiger beep schedule
    {
        FinderTracker tr;
        tr.reset();
        assert(tr.isStale(1000));
        tr.push(-85, 1000);
        assert(!tr.isStale(1500));
        assert(FinderTracker::beepIntervalMs(-40) < FinderTracker::beepIntervalMs(-85));
        assert(FinderTracker::beepFreqHz(-40) > FinderTracker::beepFreqHz(-85));

        uint16_t freq = 0, dur = 0;
        assert(tr.pollBeep(1500, true, freq, dur));
        assert(freq >= 520 && freq <= 1860 && dur > 0);
        assert(!tr.pollBeep(1550, true, freq, dur));
        assert(!tr.pollBeep(6000, true, freq, dur)); // stale > 3.5s

        // Trend & radar distance helpers
        tr.reset();
        tr.push(-80, 1000);
        tr.push(-78, 1100);
        tr.push(-76, 1200);
        tr.push(-65, 1300);
        tr.push(-62, 1400);
        tr.push(-60, 1500);
        assert(tr.trendDelta() > 0 && tr.trend(1600) == SignalTrend::Closer);
        tr.push(-45, 1700);
        tr.push(-44, 1720);
        tr.push(-44, 1740);
        assert(tr.trend(1750) == SignalTrend::Here);
        char distBuf[12]{};
        FinderTracker::formatDistance(-55, distBuf, sizeof(distBuf));
        assert(strcmp(distBuf, "~1.5m") == 0);
        const uint8_t macA[6] = {1, 2, 3, 4, 5, 6};
        assert(FinderTracker::angleForMac(macA) == FinderTracker::angleForMac(macA));
        assert(FinderTracker::angleForMac(macA) < 360);
        assert(FinderTracker::radiusForRssi(-35, 40) < FinderTracker::radiusForRssi(-90, 40));
    }

    // 9. Format helpers
    {
        char buf[32]{};
        formatPortMask(LanPort::Ssh | LanPort::Rtsp, buf, sizeof(buf));
        assert(strcmp(buf, "22 554") == 0);
        formatMdnsMask(MdnsSvc::AirPlay | MdnsSvc::Ipp, buf, sizeof(buf));
        assert(strcmp(buf, "AirPlay IPP") == 0);
    }
}

static void testSignalMap() {
    using State = SignalMap::State;
    SignalMap map;
    assert(!map.started() && !map.update(10, 1, -30));
    map.begin(42, 0);
    assert(map.state() == State::Sampling && map.bestX() == -1);
    // A cached result, a late result and malformed RSSI must all be ignored.
    assert(!map.update(50, 42, -50));
    assert(!map.update(70, 41, -48));
    assert(!map.update(80, 43, 0));
    assert(!map.update(90, 43, -127));
    assert(map.update(100, 43, -72));
    assert(!map.update(110, 43, -30) && map.progress() == 1);
    assert(map.update(200, 44, -15));
    assert(map.value(6, 4) == SignalMap::empty);
    assert(map.update(300, 45, -70));
    assert(map.state() == State::Saved && map.value(6, 4) == -70);
    assert(!map.update(400, 46, -100) && map.value(6, 4) == -70);

    // Repeated steps discard partial batches and ignore the sweep already in flight.
    assert(map.move(1, 0, 47, 410));
    assert(!map.update(430, 47, -20));
    assert(map.update(500, 48, -22));
    assert(map.move(0, -1, 49, 520));
    assert(!map.update(600, 49, -30));
    assert(map.value(7, 4) == SignalMap::empty && map.progress() == 0);
    assert(map.update(700, 50, -55));
    assert(map.update(800, 51, -54));
    assert(!map.update(5799, 52));
    assert(map.update(5800, 52) && map.state() == State::Lost);
    assert(map.progress() == 0 && map.bestX() == 6);
    assert(map.update(5900, 53, -46));
    assert(map.update(6000, 54, -45));
    assert(map.state() == State::Sampling);
    assert(map.update(6100, 55, -47));
    assert(map.bestX() == 7 && map.bestY() == 3 && map.value(7, 3) == -46);
    assert(map.update(11100, 56) && map.state() == State::Lost);
    assert(map.update(11200, 57, -100) && map.state() == State::Saved);
    assert(map.value(7, 3) == -46);

    // A retry preserves the prior reading until the replacement is complete.
    map.resume(58, 11300);
    assert(map.update(11400, 59, -90));
    assert(map.value(7, 3) == -46);
    assert(map.update(11500, 60, -92));
    assert(map.update(11600, 61, -91));
    assert(map.bestX() == 6 && map.bestY() == 4 && map.value(7, 3) == -91);
    map.resume(62, 11700);
    for (uint32_t i = 1; i <= 3; ++i) assert(map.update(11700 + i, 62 + i, -70));
    assert(map.bestX() == 6 && map.bestY() == 4);

    // Exercise every cell and boundary, including return visits on a new grid.
    map.begin(65, 12000);
    assert(map.bestX() == -1 && map.value(7, 3) == SignalMap::empty);
    assert(!map.move(1, 1, 65, 12000) && !map.move(0, 0, 65, 12000));
    while (map.move(-1, 0, 65, 12000)) {}
    while (map.move(0, -1, 65, 12000)) {}
    assert(map.x() == 0 && map.y() == 0);
    uint32_t seq = 65;
    for (int j = 0; j < SignalMap::rows; ++j) {
        const int dx = (j % 2 == 0) ? 1 : -1;
        for (int i = 0; i < SignalMap::cols; ++i) {
            for (int k = 0; k < 3; ++k) {
                ++seq;
                assert(map.update(12000 + seq, seq, -100 + i + j));
            }
            assert(map.value(map.x(), j) == -100 + i + j);
            assert(map.move(dx, 0, seq, 12000 + seq) == (i + 1 < SignalMap::cols));
        }
        assert(map.move(0, 1, seq, 12000 + seq) == (j + 1 < SignalMap::rows));
    }
    assert(map.bestX() == 12 && map.bestY() == 8);
    map.invalidate();
    assert(!map.started() && map.value(12, 8) == SignalMap::empty);

    // Both counters can wrap independently.
    map.resume(0xfffffffeu, 0xffffff00u);
    assert(map.update(0xffffff80u, 0xffffffffu, -60));
    assert(map.update(10, 0, -61));
    assert(!map.update(20, 0xffffffffu, -99));
    assert(map.update(50, 1, -62) && map.value(6, 4) == -61);
    assert(map.update(5050, 2, -60, 5000) && map.state() == State::Lost);
    assert(!map.update(5100, 3, -45, 5050));
    assert(map.update(5200, 4, -45, 100) && map.state() == State::Saved);
    assert(map.value(6, 4) == -61);

    // Independent of the input order, a lone extreme cannot determine a cell.
    for (int outlier = 0; outlier < 3; ++outlier) {
        for (int extreme : {-105, -15}) {
            map.begin(0, 0);
            for (int i = 0; i < 3; ++i) {
                assert(map.update(100 * (i + 1), i + 1, i == outlier ? extreme : -67));
            }
            assert(map.value(6, 4) == -67);
        }
    }
}

static void testJsonMini() {
    using namespace krax::json_mini;

    // extractString + escape decoding
    char buf[64]{};
    assert(extractString("{\"cmd\":\"ota_begin\",\"msg\":\"hi\\n\\\"krax\\\"\"}", "cmd", buf, sizeof(buf)));
    assert(strcmp(buf, "ota_begin") == 0);
    assert(extractString("{\"msg\":\"hi\\n\\\"krax\\\"\"}", "msg", buf, sizeof(buf)));
    assert(strcmp(buf, "hi\n\"krax\"") == 0);
    assert(!extractString("{\"cmd\":123}", "cmd", buf, sizeof(buf)));

    // jsonEscape
    jsonEscape("a\"b\\c\nd\te", buf, sizeof(buf));
    assert(strcmp(buf, "a\\\"b\\\\c\\nd\\te") == 0);

    // extractOptionalPass
    bool present = true;
    assert(extractOptionalPass("{\"ssid\":\"net\"}", buf, sizeof(buf), present) && !present);
    assert(extractOptionalPass("{\"pass\":null}", buf, sizeof(buf), present) && !present);
    assert(extractOptionalPass("{\"pass\":\"secret\"}", buf, sizeof(buf), present) && present && strcmp(buf, "secret") == 0);
    assert(!extractOptionalPass("{\"pass\":42}", buf, sizeof(buf), present));

    // extractUInt (valid, negative, non-int, overflow)
    size_t u = 0;
    assert(extractUInt("{\"size\":12345}", "size", u) && u == 12345u);
    assert(!extractUInt("{\"size\":-1}", "size", u));
    assert(!extractUInt("{\"size\":12.5}", "size", u));
    assert(!extractUInt("{\"size\":\"12\"}", "size", u));
    assert(!extractUInt("{\"size\":999999999999999999999999999999}", "size", u));

    // extractBool
    assert(extractBool("{\"ok\":true}", "ok", false) == true);
    assert(extractBool("{\"ok\":false}", "ok", true) == false);
    assert(extractBool("{\"other\":1}", "ok", true) == true);

    // decodeBase64 valid vectors
    uint8_t out[16]{};
    assert(decodeBase64("YWJj", out, sizeof(out)) == 3 && memcmp(out, "abc", 3) == 0);
    assert(decodeBase64("aGVsbG8=", out, sizeof(out)) == 5 && memcmp(out, "hello", 5) == 0);
    assert(decodeBase64("YQ==", out, sizeof(out)) == 1 && out[0] == 'a');

    // decodeBase64 strict padding & malformed rejection
    assert(decodeBase64("YQ=", out, sizeof(out)) == 0);
    assert(decodeBase64("YQ===", out, sizeof(out)) == 0);
    assert(decodeBase64("aGVsbG8==", out, sizeof(out)) == 0);
    assert(decodeBase64("YWJj=", out, sizeof(out)) == 0);
    assert(decodeBase64("YQ=A", out, sizeof(out)) == 0);
    assert(decodeBase64("A", out, sizeof(out)) == 0);
    assert(decodeBase64("YW*j", out, sizeof(out)) == 0);
    assert(decodeBase64("YWJj", out, 2) == 0);

    // IEEE 802.3 CRC-32 standard check vector ("123456789" -> 0xCBF43926)
    const uint8_t vec[] = {'1','2','3','4','5','6','7','8','9'};
    const uint32_t crc = crc32Update(0, vec, sizeof(vec));
    assert(crc == 0xCBF43926u);
    char hex[9]{};
    crc32Hex(crc, hex);
    assert(strcmp(hex, "cbf43926") == 0);
    // Incremental CRC matches single pass
    const uint32_t inc = crc32Update(crc32Update(0, vec, 4), vec + 4, 5);
    assert(inc == crc);
}

static void testKbcFormat() {
    using namespace krax::vm;
    assert(kKbcMagic[0] == 'K' && kKbcMagic[1] == 'B' && kKbcMagic[2] == 'C' && kKbcMagic[3] == '1');
    assert(kKbcVersion == 1);
    assert(kKbcMaxFileSize == 32768u);
    assert(requiredPermForSyscall(KbcSys::UiTheme) == KbcPerm::Ui);
    assert(requiredPermForSyscall(KbcSys::StoreGet) == KbcPerm::Storage);
    assert(requiredPermForSyscall(KbcSys::LedSet) == KbcPerm::Led);
    assert(requiredPermForSyscall(KbcSys::AudioTone) == KbcPerm::Audio);
    assert(requiredPermForSyscall(KbcSys::IrSony) == KbcPerm::Ir);
    assert(requiredPermForSyscall(KbcSys::I2cRead) == KbcPerm::Bus);
    assert(requiredPermForSyscall(KbcSys::WifiScan) == KbcPerm::Wifi);
    assert(requiredPermForSyscall(KbcSys::BleAdv) == KbcPerm::Ble);
    assert(requiredPermForSyscall(KbcSys::HidType) == KbcPerm::Hid);
    assert(requiredPermForSyscall(0xFFFFu) == 0u);
}

int main() {
    testWifiDeauthFrame();
    testProbeSniffer();
    testSignalMap();
    testDeviceFinderCore();
    testHackShow();
    testSignals();
    testRemote();
    testWifi();
    testHome();
    testRingBuffer();
    testPowerMath();
    testNavModel();
    testJsonMini();
    testKbcFormat();
    printf("ALL CORE TESTS PASSED\n");
    return 0;
}
