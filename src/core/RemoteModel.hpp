#pragma once

#include "Config.hpp"
#include "Types.hpp"

namespace krax::remote {

enum class Page : uint8_t { Hub, Media, Mouse, Slides, Web, Edit, Desktop, Classic, Favorites, Pc, Companion, Hack, Prank };
constexpr const char* titles[] = {
    "Remote", "Media", "Mouse", "Slides", "Browser", "Edit", "Desktop", "Classic", "Favorites", "PC Lab", "Krax Desk", "Hack", "Prank"
};
constexpr Page hubPages[8] = {
    Page::Media, Page::Mouse, Page::Slides, Page::Web,
    Page::Edit, Page::Desktop, Page::Classic, Page::Hack
};
constexpr const char* profiles[] = {"Win", "Mac", "Linux"};
constexpr const char* speeds[] = {"Fine", "Normal", "Fast"};

struct Shortcut {
    uint8_t mods;
    uint8_t key;
    const char* label;
};

struct Action {
    const char* name;
    Shortcut pc;
    Shortcut mac;
    Shortcut linuxKey;

    constexpr Shortcut shortcut(uint8_t profile) const {
        if (profile == 1 && mac.label) return mac;
        if (profile == 2 && linuxKey.label) return linuxKey;
        return pc;
    }
};

// USB HID usage IDs. Only the Media bank uses the consumer usage page.
constexpr uint8_t ctrl = 1, shift = 2, alt = 4, gui = 8;
constexpr Action actions[][8] = {
    {
        {"Play", {0, 0xcd, "Pause"}},
        {"Prev", {0, 0xb6, "Track"}},
        {"Next", {0, 0xb5, "Track"}},
        {"Mute", {0, 0xe2, "Toggle"}},
        {"Vol -", {0, 0xea, "Hold"}},
        {"Vol +", {0, 0xe9, "Hold"}},
        {"Dim", {0, 0x70, "Hold"}},
        {"Bright", {0, 0x6f, "Hold"}},
    },
    {
        {"Start", {0, 0x3e, "F5"}, {gui|shift, 0x28, "Cmd Sh"}},
        {"Prev", {0, 0x50, "Left"}},
        {"Next", {0, 0x4f, "Right"}},
        {"Black", {0, 0x05, "B"}},
        {"First", {0, 0x4a, "Home"}},
        {"Last", {0, 0x4d, "End"}},
        {"White", {0, 0x1a, "W"}},
        {"End", {0, 0x29, "Esc"}},
    },
    {
        {"Back", {alt, 0x50, "Alt Left"}, {gui, 0x2f, "Cmd ["}},
        {"Fwd", {alt, 0x4f, "Alt Right"}, {gui, 0x30, "Cmd ]"}},
        {"Reload", {ctrl, 0x15, "Ctrl R"}, {gui, 0x15, "Cmd R"}},
        {"New", {ctrl, 0x17, "Ctrl T"}, {gui, 0x17, "Cmd T"}},
        {"Prev", {ctrl|shift, 0x2b, "Tab -"}},
        {"Next", {ctrl, 0x2b, "Tab +"}},
        {"Reopen", {ctrl|shift, 0x17, "Ctrl Sh T"}, {gui|shift, 0x17, "Cmd Sh T"}},
        {"Close", {ctrl, 0x1a, "Ctrl W"}, {gui, 0x1a, "Cmd W"}},
    },
    {
        {"Copy", {ctrl, 0x06, "Ctrl C"}, {gui, 0x06, "Cmd C"}},
        {"Paste", {ctrl, 0x19, "Ctrl V"}, {gui, 0x19, "Cmd V"}},
        {"Cut", {ctrl, 0x1b, "Ctrl X"}, {gui, 0x1b, "Cmd X"}},
        {"All", {ctrl, 0x04, "Ctrl A"}, {gui, 0x04, "Cmd A"}},
        {"Undo", {ctrl, 0x1d, "Ctrl Z"}, {gui, 0x1d, "Cmd Z"}},
        {"Redo", {ctrl, 0x1c, "Ctrl Y"}, {gui|shift, 0x1d, "Cmd Sh Z"}, {ctrl|shift, 0x1d, "Ctrl Sh Z"}},
        {"Find", {ctrl, 0x09, "Ctrl F"}, {gui, 0x09, "Cmd F"}},
        {"Save", {ctrl, 0x16, "Ctrl S"}, {gui, 0x16, "Cmd S"}},
    },
    {
        {"Switch", {alt, 0x2b, "Alt Tab"}, {gui, 0x2b, "Cmd Tab"}},
        {"Tasks", {gui, 0x2b, "Win Tab"}, {ctrl, 0x52, "Ctrl Up"}, {gui, 0, "Super"}},
        {"Desk", {gui, 0x07, "Win D"}, {0, 0x44, "F11"}, {gui, 0x07, "Super D"}},
        {"Shot", {gui|shift, 0x16, "Win Sh S"}, {gui|shift, 0x21, "Cmd Sh 4"}, {0, 0x46, "PrtSc"}},
        {"Left", {gui|ctrl, 0x50, "Space -"}, {ctrl, 0x50, "Space -"}, {gui, 0x4b, "Space -"}},
        {"Right", {gui|ctrl, 0x4f, "Space +"}, {ctrl, 0x4f, "Space +"}, {gui, 0x4e, "Space +"}},
        {"Zoom -", {ctrl, 0x2d, "Ctrl -"}, {gui, 0x2d, "Cmd -"}},
        {"Zoom +", {ctrl, 0x2e, "Ctrl +"}, {gui, 0x2e, "Cmd +"}},
    },
};
constexpr Action classic[] = {
    {"Lang", {0,0,"Alt Sh"}}, {"Term", {0,0,"Win R"}}, {"Hack", {0,0,"Menu"}},
    {"Cmd", {0,0,"Type"}}, {"Close", {0,0,"Alt F4"}}, {"Desk", {0,0,"Win D"}},
    {"BT", {0,0,"Pair"}}, {"Off", {0,0,"Stop"}},
};

struct HackTool {
    const char* name;
    const char* label;
    const char* cmd; // nullptr opens on-device HackShow FX
    const char* toast;
    bool fullscreen;
};

// Pure built-in Windows Win+R commands (US layout). Zero external .exe or files.
constexpr HackTool hackTools[] = {
    {"Dir /s", "C:\\ scan",
     "cmd /k color 0a & title KRAX SCAN & dir C:\\ /s",
     "Dir scan started", false},
    {"Tree", "FS tree",
     "cmd /k color 0a & title NODE TREE & tree C:\\ /f",
     "Tree scan started", false},
    {"Matrix", "Live rain",
     "cmd /v:on /k \"color 0a & title MATRIX & for /l %i in (1,0,2) do @echo !random! !random! !random! !random! !random! !random! !random! !random!\"",
     "Matrix rain started", false},
    {"Net", "IP/ports",
     "cmd /k color 0a & title NET RECON & ipconfig /all & netstat -an",
     "Net dump started", false},
    {"Sys", "ID/tasks",
     "cmd /k color 0a & title SYS DUMP & whoami & hostname & tasklist",
     "Sys dump started", false},
    {"Access", "Fake log",
     "cmd /v:on /k \"color 0a & title KRAX & echo [KRAX] LINK ESTABLISHED & (for /l %i in (1,1,40) do @echo [OK] NODE !random! DECRYPTED) & echo. & echo === ACCESS GRANTED === & echo [OK] JUST A PRANK\"",
     "Access log started", false},
    {"BSOD", "HTML blue",
     "msedge --app=\"data:text/html,<body bgcolor=0078d7 text=fff style='margin:9vw;font:3vw arial'><h1>:(</h1><p>PC ran into a problem<p><x id=p>0</x>%25<p>CRITICAL_PROCESS_DIED<script>i=0;setInterval(()=>i<100&&(p.innerHTML=++i),80)</script>\"",
     "BSOD opened", true},
    {"FX", "4 scenes", nullptr, nullptr, false},
};
static_assert(sizeof(hackTools) / sizeof(*hackTools) == 8);

// Second harmless prank bank (zero .exe, built-in Windows commands + data:text/html).
constexpr HackTool prankTools[] = {
    {"Update", "Fake Win",
     "msedge --app=\"data:text/html,<body bgcolor=006dae text=fff style='padding:18vh;text-align:center;font:3vw arial'>Working on updates<br><x id=p>0</x>%25 complete<p>Don't turn off your PC<script>i=0;setInterval(()=>i<99&&(p.innerHTML=++i),1500)</script>\"",
     "Fake update", true},
    {"Neo", "Wake up",
     "cmd /k \"color 0a & title NEO & echo Wake up, Neo... & echo The Matrix has you... & echo Follow the white rabbit. & echo. & echo Knock, knock, Neo.\"",
     "Neo opened", false},
    {"Timer", "Countdown",
     "msedge --app=\"data:text/html,<body bgcolor=000 text=0f0 style='padding:22vh;text-align:center;font:9vw monospace'><x id=t>60</x><script>i=60;setInterval(()=>t.innerHTML=i>0?--i:'PRANK:)',1e3)</script>\"",
     "Timer opened", true},
    {"BIOS", "RAM test",
     "msedge --app=\"data:text/html,<body bgcolor=000 text=ccc style='margin:6vw;font:2vw monospace'>KRAX BIOS v4.2<br>Memory Test: <x id=m>0</x>K OK<p>Press F11 to exit<script>i=0;setInterval(()=>i<65536&&(m.innerHTML=i+=256),30)</script>\"",
     "BIOS opened", true},
    {"Color", "Disco cmd",
     "cmd /k \"title KRAX & for /l %i in (1,1,4) do @for %c in (0a 0b 0e 0d 0c 0f) do @color %c & ping -n 1 127.0.0.1>nul & color 0a\"",
     "Color flash", false},
    {"Beep", "2 tones",
     "powershell -c \"[console]::beep(880,120);[console]::beep(660,120)\"",
     "Beep sent", false},
    {"Calc", "Classic",
     "calc",
     "Calc opened", false},
    {"Hack 1", "Bank 1", nullptr, nullptr, false},
};
static_assert(sizeof(prankTools) / sizeof(*prankTools) == 8);

// All eight native actions use a single keyboard chord. No desktop helper.
constexpr Action nativeTools[] = {
    {"Tasks", {ctrl | shift, 0x29, "Manager"}, {gui | alt, 0x29, "Apps"}, {gui, 0, "Overview"}},
    {"System",{gui, 0x48, "Win Pause"}, {gui, 0x36, "App prefs"}, {gui, 0x04, "Apps"}},
    {"Full",  {0, 0x44, "F11"}, {gui | ctrl, 0x09, "Cmd Ctrl F"}},
    actions[4][3], // Screenshot
    actions[4][0], // Switch apps
    actions[4][2], // Show desktop
    {"View",  {gui, 0x2b, "Win Tab"}, {ctrl, 0x52, "Ctrl Up"}, {gui, 0x2b, "Super Tab"}},
    {"Lang",  {gui, 0x2c, "Win Spc"}, {ctrl, 0x2c, "Ctrl Spc"}, {gui, 0x2c, "Super Spc"}},
};
static_assert(sizeof(nativeTools) / sizeof(*nativeTools) == 8);

// Krax Desk registers only the indicated number-row combinations.
constexpr uint8_t deskMods = ctrl | shift | alt;
constexpr Action pcTools[] = {
    {"Live",  {deskMods, 0x1e, "CPU RAM"}},
    {"Rain",  {deskMods, 0x1f, "Matrix"}},
    {"100x",  {deskMods, 0x20, "Hacked"}},
    {"Pad",   {deskMods, 0x21, "Text US"}},
    {"Tasks", {ctrl | shift, 0x29, "Windows"}},
    {"Meter", {deskMods, 0x23, "Resmon"}},
    {"BT",    {deskMods, 0x24, "Settings"}},
    {"FX",    {0, 0, "Original"}},
};
static_assert(sizeof(pcTools) / sizeof(*pcTools) == 8);

// Stored IDs are one-based; keep bank order independent of the launcher.
constexpr uint8_t bankCount = sizeof(actions) / sizeof(actions[0]);
constexpr uint8_t actionId(Page page, uint8_t slot, const AppConfig& cfg) {
    if (slot >= 8) return 0;
    if (page == Page::Favorites) {
        const auto id = cfg.favorites[slot];
        return id <= bankCount * 8 ? id : 0;
    }
    if (page == Page::Media) return slot + 1;
    if (page < Page::Slides || page > Page::Desktop) return 0;
    return (static_cast<uint8_t>(page) - 2) * 8 + slot + 1;
}

constexpr const Action& lookup(uint8_t id) {
    return (id >= 1 && id <= bankCount * 8)
               ? actions[(id - 1) / 8][(id - 1) % 8]
               : actions[0][0];
}

constexpr bool pinned(const AppConfig& cfg, uint8_t id) {
    if (id) for (auto v : cfg.favorites) if (v == id) return true;
    return false;
}

enum class Pin { Added, Removed, Full, Invalid };
inline Pin togglePin(AppConfig& cfg, uint8_t id) {
    if (!id || id > bankCount * 8) return Pin::Invalid;
    for (auto& v : cfg.favorites) {
        if (v == id) { v = 0; return Pin::Removed; }
    }
    for (auto& v : cfg.favorites) {
        if (!v || v > bankCount * 8) { v = id; return Pin::Added; }
    }
    return Pin::Full;
}

constexpr char lower(char c) {
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

struct Motion {
    int8_t x = 0, y = 0;
    uint32_t started = 0, refreshed = 0, last = 0;

    // Repeat refreshes a short lease. A missing release cannot move forever.
    bool input(const KeyEvent& e, uint32_t now) {
        int8_t dx = 0, dy = 0;
        const char ch = lower(e.ch);
        if (ch == 'w' || e.code == KeyCode::Up) dy = -1;
        else if (ch == 's' || e.code == KeyCode::Down) dy = 1;
        else if (ch == 'a' || e.code == KeyCode::Left) dx = -1;
        else if (ch == 'd' || e.code == KeyCode::Right) dx = 1;
        else return false;
        if (e.type == KeyEventType::Release) {
            if (dx == x) x = 0;
            if (dy == y) y = 0;
        } else if (e.type == KeyEventType::Press) {
            if (!x && !y) started = now;
            if (dx) x = dx;
            if (dy) y = dy;
            refreshed = last = now;
        } else if ((dx && dx == x) || (dy && dy == y)) {
            refreshed = now;
        }
        return true;
    }

    bool due(uint32_t now) {
        if (now - refreshed > 550 || now - started > 10000) x = y = 0;
        if ((!x && !y) || now - last < 16 || now - started < 130) return false;
        last = now;
        return true;
    }

    int8_t step(uint8_t speed, uint32_t now) const {
        const int8_t base[] = {1, 4, 9};
        const uint8_t idx = speed < 3 ? speed : 1;
        const auto age = now - started;
        return base[idx] * (age > 900 ? 3 : age > 400 ? 2 : 1);
    }
};

} // namespace krax::remote
