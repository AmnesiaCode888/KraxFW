# KraxFW Architecture Design (M5Stack Cardputer-Adv)

## 1. Goal & Target Hardware
Build a lean, modular, Bruce-style multitool firmware foundation (`KraxFW`) for **M5Stack Cardputer-Adv**:
- MCU: **Stamp-S3A** (`ESP32-S3FN8`, dual-core 240 MHz, 8 MB Flash, **0 PSRAM**).
- Display: ST7789V2 1.14" IPS LCD (`135x240` native, `offset_x=52`, `offset_y=40`, `invert=true`, rotated to `240x135` landscape, BL PWM on `GPIO38` — note shared rail with RGB LED on `GPIO21`).
- Internal I2C (`SDA=8`, `SCL=9`, 400 kHz): `TCA8418` keyboard (`0x34`, `INT=11`), `BMI270` IMU (`0x69`), `ES8311` audio codec (`0x18`).
- Battery: resistor divider `Vbat/2` on `GPIO10` (`ADC1`, `ADC_11db`, no gas-gauge IC).
- Expansion: microSD/RF SPI (`CLK=40`, `MOSI=14`, `MISO=39`, `CS=12`), IR TX (`GPIO44`), Grove I2C (`SDA=2`, `SCL=1`), `BtnG0` (`GPIO0`), 14-pin EXT header.

## 2. Stack Decision
- **PlatformIO + `espressif32` (Arduino-ESP32 2.0.17) + thin custom HAL + `LovyanGFX`**.
- Compiler flags: C++17, `-Os`, `-fno-exceptions`, `-fno-rtti`, `ARDUINO_USB_MODE=1`, `ARDUINO_USB_CDC_ON_BOOT=1`.
- Rejected: `M5Unified`/`M5Cardputer` (extra Flash/SRAM overhead and hidden bus state), pure ESP-IDF (slower integration with Arduino RF/IR/NFC/BadUSB module ecosystem).

## 3. Layering & Dependency Rule
Strict one-way dependencies:
`core/` -> `hal/` -> `ui/` -> `modules/` -> `app/`

- `src/core/`: pure utilities (`Result<T>`, `RingBuffer`, `PowerMath`, `NavModel`, `Logger`, `Config`, `MemoryStats`). Zero heap churn, portable logic tested on host/target.
- `src/hal/`: single `Hal` aggregate owning `I2cBus`, `Display`, `Keyboard` (direct TCA8418 FIFO driver + exact M5Stack `7x8 -> 4x14` remap), `Power` (multisampled calibrated ADC + EMA + LiPo LUT), `SettingsStore` (NVS `Preferences`), and lazy hardware probes (`Peripherals`).
- `src/ui/`: `Theme` (graphite dark surface + blue default accent + NVS presets), `Layout` tokens, `DirtyCanvas` (static `240x16` RGB565 strip buffer = **7.68 KB** SRAM, zero 64.8 KB full framebuffer), and reusable `Widgets`.
- `src/modules/`: `IModule` lifecycle + compile-time `ModuleRegistry` backed by a single reusable placement-new static arena (512 B). Only one module exists in memory at a time.
- `src/app/`: `HomeView`, `CategoryView`, and `AppKernel` (fixed-rate loop, dirty-region tracking, idle dimmer, heap leak watchdog).

## 4. RAM & Flash Budget Strategy
- **Strip rendering**: `240 x 16 x 2 B = 7,680 B` static BSS buffer instead of `64,800 B` full framebuffer (saves **~57 KB** SRAM).
- **Zero-heap hot path**: no `String`, `std::vector`, or `std::function` in `core/`, `hal/`, `ui/`, or `app/`.
- **Flash layout (`partitions_8MB.csv`)**: `nvs` (20 KB), `otadata` (8 KB), `app0` (3 MB), `app1` (3 MB), `spiffs`/LittleFS (1.875 MB), `coredump` (64 KB).
- **Leak guard**: `AppKernel` records `esp_get_free_heap_size()` before `onEnter` and compares after `onExit`, logging any retained heap delta.

## 5. Initial Modules & UI
- **Categories (8 tiles, 2x4 grid)**: `WiFi`, `BLE`, `RF / Sub`, `IR`, `BadUSB`, `Files`, `Tools`, `System`.
- **Working now**:
  - `Tools`: `I2C Scanner` (internal `G8/G9` + Grove `G2/G1`), `Key Tester` (raw TCA8418 events, modifiers, matrix coords, Fn/Shift/Ctrl/Alt/Opt).
  - `System`: `Battery & Power` (mV, %, EMA, trend/USB heuristic, deep sleep), `Chip & Memory` (ESP32-S3 stats, Flash, free/min/max-alloc heap, HW probe badges), `Settings` (brightness, auto-dim timeout, accent preset, heap HUD toggle, NVS save/reset, reboot, deep sleep).
- **Clean stubs**: `WiFi`, `BLE`, `RF / Sub`, `IR`, `BadUSB`, `Files` via zero-overhead `StubModule` ready to be replaced one entry at a time in `ModuleRegistry.cpp`.

## 6. Verification Plan
1. Validate pure core logic (`PowerMath`, `RingBuffer`, `NavModel`) via `test/test_core/test_main.cpp` (compiled & run cleanly on ESP32 or host if available).
2. Build `pio run -e cardputer-adv` with clean compilation and inspect static RAM/Flash usage.
3. Flash to `COM3` (`pio run -e cardputer-adv -t upload --upload-port COM3`).
4. Capture boot serial log over `COM3` confirming display/keyboard init, I2C probes (`0x34`, `0x69`, `0x18`), battery reading, and heap watermark.
