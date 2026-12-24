# KraxFW (M5Stack Cardputer-Adv)

Lean, modular multitool firmware for **M5Stack Cardputer-Adv** (`Stamp-S3A` / `ESP32-S3FN8`, 8 MB Flash, 0 PSRAM) — **USB/BLE HID Remote**, **WiFi/LAN & BLE Scanner**, **Device Finder**, **IR Remote**, and **Hardware Tools**.

![KraxFW on M5Stack Cardputer-Adv](docs/launcher/social-preview.png)

> **Quick links:** [Interactive preview](docs/launcher/sigil.html) · [Remote panel](docs/launcher/remote.png) · [WiFi suite](docs/launcher/wifi.png) · [Build & Flash](#build--flash) · [License](#license)

## Remote PC

Remote is selected on boot. Press **Enter** or **3** on Home, then **1** for USB-C
or **2** for Bluetooth. Pair with **Krax-Remote**. The Bluetooth panel opens
once the encrypted link and keyboard notifications are ready. If a previously
paired device only recognizes the keyboard, remove the pairing on the host
and pair again to refresh the HID services.

[Interactive preview](docs/launcher/sigil.html) · [Control panel](docs/launcher/remote.png)

| Key | Panel | Controls |
| --- | --- | --- |
| 1 | Media | Play/pause, previous, next, mute. Hold 5/6 for volume or 7/8 for brightness on supported hosts. |
| 2 | Mouse | WASD or arrows move. Enter, Space and M click left, right and middle. Q/E scroll. G toggles drag. Tab cycles three speeds. Drag releases after 5 seconds without movement. |
| 3 | Slides | Start, previous, next, black screen, first, last, white screen and end. Start runs a local timer. End clears it. |
| 4 | Web | Back, forward, reload, new tab, previous/next tab, reopen and close tab. |
| 5 | Edit | Copy, paste, cut, select all, undo, redo, find and save. |
| 6 | Desk | Switch apps, overview, desktop, screenshot, previous/next workspace and zoom. |
| 7 | Classic | Original Windows panel with its original 1–8 assignments. |
| 8 | Fav | Eight saved shortcuts. Removing one keeps all other numbers stable. |

Use the arrows to highlight a shortcut, **Enter** to send it, or **1–8** to
send directly. **F** pins or unpins the highlighted action on the five shortcut
panels or Favorites. **O** changes the Windows, macOS or Linux profile. Some
shortcuts depend on the foreground app and desktop settings. Classic uses
Windows shortcuts in all profiles. The profile, pointer speed and favorites
are stored in NVS. Existing v0.3 display and navigation preferences are migrated.

**Tab** opens Favorites from Controls. **Esc** (Fn + backtick) or **G0**
returns to Controls, disconnects from Controls, then exits to Home.
A lost link pauses input and waits for the selected transport. USB does not
automatically take over from Bluetooth. Reconnection opens Controls.

### PC Lab

With a USB or Bluetooth keyboard connection, press **H** on Controls or
**Classic → 3**. The first eight actions work without installing Krax Desk.
Press **O** to cycle profiles. The host interprets the shortcuts and some
Linux desktop environments and applications use different bindings.

| Key | Windows | macOS | Linux (GNOME-style) |
| --- | --- | --- | --- |
| 1 | Task Manager | Force Quit dialog | Overview |
| 2 | System information | App preferences | App grid |
| 3 | Full screen | Full screen | Full screen |
| 4 | Snipping overlay | Selection screenshot | Print Screen |
| 5 | Switch app | Switch app | Switch app |
| 6 | Show desktop | F11 | Super+D |
| 7 | Task view | Mission Control | Switch app |
| 8 | Win+Space | Ctrl+Space | Super+Space |

PC Lab sends individual shortcuts without typing commands. Key 8 asks the OS
to cycle input sources. Check the indicator in the target window. A keyboard
HID connection does not report its active input source. Classic's original
text-based actions still assume a US layout and Caps Lock off.

### Optional Windows companion

Start **KraxDesk.exe** on your own Windows PC, then use **H → D**.
Keys 1–4 show CPU/RAM history, code rain, HACKED ×100 or a text pad.
5 opens Task Manager, 6 opens Resource Monitor and 7 opens Bluetooth settings.
8 opens the original FX menu. The companion registers Ctrl+Alt+Shift with
1–4, 6 and 7 on the number row while open. A footer reports conflicts.

The top-right indicator reads the active Windows input language. Pad selects
the standard US layout in its own window if installed and the checkbox is on.
Leaving Pad restores the prior selection unless you changed it yourself.
Pad only edits text. You can copy it with the on-screen button.
See [Krax Desk source](tools/KraxDesk/KraxDesk.cs).

### Hack FX

Press **H** on the Remote connection screen for a local preview. With a USB
or Bluetooth connection, press **H → X** on Controls.
The menu starts in LOCAL mode every time. **1–4** start or switch effects
(HACKED ×100, Code rain, Vault, Signal). **Enter** pauses, resumes or replays.
**Esc** stops the effect, then returns to the previous panel.

[hack.html](docs/launcher/hack.html) opens directly to a blue-screen simulation.
It reaches 100% in eight seconds and stays there. Double-click to toggle
fullscreen or press Esc to leave fullscreen. For Remote control select PC DEMO
with **Tab** and keep the browser focused. **1–4** restart the same screen,
**5** pauses or resumes and **0** stops at zero. The four local effects
remain available on the Cardputer.

## Home screen

The pet and category list appear on boot. Left, Right and Tab move the cursor.
Down reveals the five keys with the same selection. Esc, Backspace, G0 or
Up from the top row returns to the pet. Enter and Space open the selection.
Number keys 1–5 open a category directly in either view.

The 112 ms reveal updates only newly exposed scanlines within the 106 px
content area. There is no idle animation or second framebuffer. The Light
palette is available under System → Settings → Theme.

[Interactive preview](docs/launcher/sigil.html) · [Logo](docs/launcher/krax.svg)

## Signals

Press **5 → 1 → Enter** and point the IR emitter at your TV. **Esc** or
**Enter** stops a running pass. A second Esc returns to Signals. The counter
shows how many commands were transmitted. The [Cardputer-Adv](https://docs.m5stack.com/en/core/Cardputer-Adv)
has an emitter on GPIO44 and receives no acknowledgement from a TV.

| Key | Screen | Controls |
| --- | --- | --- |
| 1 | TV Off | Enter starts a single pass. Tab or Left/Right changes mode while stopped. |
| 2 | TV remote | Tab cycles Samsung, LG, Sony and Toshiba. Use arrows and Enter or 1–8. Key 1 toggles power, 7 sends Off, 8 sends On. |
| 3 | LED strip | 1–8 control power, colors and brightness on compatible NEC strips. |
| 4 | Custom code | Tab or Up/Down selects a field. Left/Right changes it. Type hex digits into the address and command fields, then press Enter. For a standard NEC address, enter four digits with leading zeros. |

**All brands** sends four discrete Off commands and 55 other TV Power
codes in about nine seconds. Power can switch a sleeping TV on. **Off only**
sends just the four discrete commands. If your TV ignores discrete Off,
**Power x4** toggles the four main profiles instead. Use the individual
remote to target a known brand. Support varies by model.

Code references include [Samsung](https://manuals.plus/devices/irdb/device/tvs-samsung-brand-profiles),
[LG](https://gscs-b2c.lge.com/open/downloadFile?fileId=KROWM000093567.pdf#page=56),
[Sony](https://www.hifi-remote.com/sony/Sony_tv.htm),
[Toshiba](https://manuals.plus/devices/irdb/device/tvs-toshiba-brand-profiles)
and [Flipper's TV IR library](https://github.com/flipperdevices/flipperzero-firmware/blob/dev/applications/main/infrared/resources/infrared/assets/tv.ir).

## WiFi

Press 1 on Home, then 1–4 to open a tool. Esc goes back one level.
[Dark and light screen previews](docs/launcher/wifi.png) use simulated readings.

| Key | Screen | Controls |
| --- | --- | --- |
| 1 | Networks | Arrows move through the list or detail pages. Enter toggles details. Tab refreshes in place. The list holds 18 entries. A count such as 18/24 shows the display limit. |
| 2 | Channel map | Arrows inspect channels 1–13. Tab refreshes. The suggestion compares 1, 6 and 11 by nearby AP counts. It estimates congestion without measuring airtime or throughput. |
| 3 | Live signal | Enter locks or unlocks the current network. Tab resets to Auto. Each point is one completed reading. Gaps indicate missing samples. Changing networks starts a new trace. |
| 4 | Radio info | Tab refreshes local MAC addresses and the transmit power limit. Free heap updates automatically. |

During an update, the last list or map remains usable. STALE marks a failed refresh with previous data still on screen. Tab retries.

## Tools
- **Signals (4)** includes TV Off, TV remote, LED strip and Custom code.
- **WiFi Suite (4):** `Networks`, `Channel map`, `Live signal`, `Radio info`.
- **BLE Suite (3, `NimBLE-Arduino`):** `Scanner`, `Signal Radar` (live RSSI tracker + sparkline + NEAR/MID/FAR), `Env Stats` (Public/Random, Named, RSSI distribution).
- **Remote PC → Classic (USB / BLE HID):** `Start (USB)` → `Link BT` (`ms-settings:bluetooth` pairing helper) or direct `Bluetooth` (`Krax-Remote`). Actions: `Lang` (`Alt+Shift`), `Term` (`Win+R cmd`), `Hack` (PC Lab), `Cmd` (live typing console), `Close` (`Alt+F4`), `Desk` (`Win+D`), `BT` pair, `Off` (disconnect & free BLE RAM).
- **System & Hardware Suite (7):** `Settings` (NVS, brightness, auto-dim off by default, 6 themes incl. Mono and Light), `Battery & Power`, `Chip & Memory`, `IR Remote` (GPIO44, TV and LED profiles), `RGB LED` (`WS2812` on `GPIO21`, Rainbow mode), `I2C Scanner` (internal `G8/G9` + Grove `G2/G1`), `Key Tester`.

## Architecture
- `src/core/` — Zero-heap utilities (`Result<T>`, `RingBuffer`, `PowerMath`, `NavModel`, `Logger`, `Config`, `MemoryStats`).
- `src/hal/` — `BoardPins`, `I2cBus` (FreeRTOS mutex), `Display` (ST7789V2 `LovyanGFX`, `SPI3_HOST`, `G38` 256 Hz PWM), `Keyboard` (direct `TCA8418` + `BtnG0`), `Power` (`GPIO10` ADC), `SettingsStore` (direct NVS), `HidRemote` (TinyUSB + NimBLE), `IrTx` (RMT 36/38/40 kHz).
- `src/ui/` — Dark and light themes + `240×16` strip buffer (**7.68 KB** static SRAM) + reusable widgets.
- `src/modules/` — `IModule` + static `ModuleRegistry` backed by one reusable **4 KB** placement-new arena.

## Build & Flash

### Quick Flash (Prebuilt Release)

Grab the latest `KraxFW-*-cardputer-adv.bin` from **Releases** (or flash via `esptool` / M5Burner-compatible tools at offset `0x10000` on an 8 MB Cardputer-Adv).

### Build from Source

Requires [PlatformIO](https://platformio.org/) (CLI or VS Code extension) targeting `cardputer-adv` (`ESP32-S3FN8`, 8 MB Flash, 0 PSRAM).

```bash
# Build firmware
pio run -e cardputer-adv

# Flash over USB-C and open serial monitor
pio run -e cardputer-adv -t upload -t monitor

# Run host-independent core logic tests (when configured)
pio test
```

## Notes & Current Status

- Current firmware image (`v0.1`): **1.19 MB** (`firmware.bin`, ~40% of the 3 MB `app0` OTA slot), **78.6 KB** static DRAM (`data + bss`).
- Saved WiFi credentials in `WifiCredsStore` are stored in NVS in plain binary form (no flash encryption configured by default). Only store credentials you are comfortable keeping on your own device.
- Intended strictly for personal, educational, and authorized testing use on hardware and networks you own.

## License

Source-available for **noncommercial** use and forks under the [PolyForm Noncommercial License 1.0.0](https://polyformproject.org/licenses/noncommercial/1.0.0/). See [LICENSE](LICENSE) for details. Commercial use, resale, or redistribution in commercial products requires explicit written permission.
