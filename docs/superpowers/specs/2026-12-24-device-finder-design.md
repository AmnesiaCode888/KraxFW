# KraxFW Device Discovery & Proximity Finder Design

## Summary
Add cross-radio device discovery, Wi-Fi STA connection with saved credentials, LAN enumeration, multi-signal device fingerprinting, and a visual + acoustic proximity finder to **KraxFW** on **M5Stack Cardputer-Adv** (`ESP32-S3FN8`, 8 MB Flash, 0 PSRAM, ST7789V2 `240x135`, `TCA8418`, `ES8311`).

## Subsystems (Strict Layering: `core/` -> `hal/` -> `ui/` -> `modules/` -> `app/`)

1. **Core Fingerprinting & Models (`src/core/`)** — Zero-heap, pure C++17, host-tested:
   - `DeviceClassifier.{hpp,cpp}`: unified classifier consuming MAC/OUI, random/LAA flag, GAP/SSID/hostname/SSDP text, BLE Manufacturer Data (Apple Continuity `0x004C`, Microsoft CDP/Swift Pair `0x0006`, Samsung `0x0075`, Xiaomi `0x038F`), BLE 16-bit Service UUIDs (Fast Pair `0xFE2C`, Find My `0xFD44`, SmartTag `0xFD5A`, Tile `0xFEED`/`0xFEEC`, A2DP/HFP/LE Audio, HID, Matter, etc.), GAP Appearance, TCP port mask (`22, 80, 443, 445, 548, 554, 631, 3389, 5000, 8008, 8009, 9100, 62078`), mDNS service mask, and AP/gateway hints. Outputs `DeviceKind`, `confidence (0..100)`, `vendor`, `modelHint[24]`, and short `reason`.
   - `FinderModel.hpp`: EMA RSSI smoothing, proximity zones (`COLD`, `WARM`, `HOT`, `NEAR`), 28-sample sparkline, stale/lost detection, and Geiger-counter tone scheduler (interval `900..75 ms`, frequency `520..1850 Hz`).
   - `LanModel.hpp`: bitmasks for probed TCP ports & mDNS services, `/24` host iterator, compact IP/MAC formatters, and zero-heap SSDP header parser.

2. **Hardware Abstraction (`src/hal/`)**:
   - `BoardPins.hpp`: corrected Cardputer-Adv ES8311 pin direction comments (`GPIO42` = ESP32->ES8311 Speaker `DOUT`, `GPIO46` = ES8311->ESP32 Mic `DIN`).
   - `Audio.{hpp,cpp}`: lazy ES8311 + `I2S_NUM_0` TX-only speaker driver (BCLK-as-MCLK `Reg 0x01=0xBF`, `16 kHz`, 32-bit stereo frame -> `BCLK = 64 * Fs`). Uses zero RAM/power when idle; non-blocking short enveloped sine ticks for Geiger proximity feedback.
   - `WifiCredsStore.{hpp,cpp}`: separate NVS blob (`"wifi_v1"` in `"kraxfw"` namespace) with FNV-1a checksum storing up to 6 saved Wi-Fi networks without altering `AppConfig` schema v3.

3. **Modules (`src/modules/`)** — Single active module in `ModuleRegistry` (`kArenaSize = 4096`):
   - `FinderBridge` + `FinderModule`: unified proximity radar supporting `BLE` (active MAC-filtered sweeps), `WiFi AP` (channel-focused BSSID scans), and `WiFi Client` (dual mode: **RF Sniff** via `esp_wifi_set_promiscuous` reading `addr2 == targetMac` true client TX RSSI with optional ARP/UDP wake nudge, or **Ping/ARP** reachability check). Visual pulse arc + sparkline + ES8311 Geiger sound (`M` mute, `+/-` volume).
   - `WifiLanModule`: Wi-Fi network picker + keyboard password editor + saved network manager + staged non-blocking LAN scanner (ARP sweep -> mDNS service query -> SSDP `M-SEARCH` -> non-blocking TCP port probe). Progressive re-classification updates rows live. Pressing `F` jumps into `FinderModule` on the selected host.
   - Upgraded `WifiScanModule`: AP vendor/type badges via `DeviceClassifier`, rich detail card with **Connect** (`C` / `Enter` menu) and **Find** (`F`).
   - Upgraded `BleScanModule`: parses Manufacturer Data, 16-bit Service UUIDs, Appearance, and TX Power; classifies devices live with type badge + confidence + evidence string; `F` jumps straight into `FinderModule`.

4. **Kernel Integration (`src/app/`)**:
   - `AppContext::openModule(const char* id)` queues a safe post-`onInput` module launch (pushing onto `NavStack<6>` so `Esc` returns straight to the caller).
   - `CategoryView`: `visibleRows = 4` for `WiFi`/`Signals` to avoid clipping row 5+ when scrolled.

## Key Constraints & Honest Limits
- **No PSRAM**: all tables reside in Flash (`constexpr`), one module lives in the 4 KB static arena, `Audio` frees I2S DMA on exit.
- **Wi-Fi client RSSI**: `addr2` (transmitter) is strictly checked in promiscuous mode so router-relayed frames (`addr2 == BSSID`) are never misreported as client RSSI.
- **Randomized MACs**: LAA bit (`mac[0] & 0x02`) and BLE random address types are flagged explicitly instead of misattributing a vendor OUI.
- **Sound target**: sound plays from the Cardputer-Adv's `ES8311` speaker as a directional Geiger locator (remote devices cannot be forced to ring universally over Wi-Fi/BLE).
