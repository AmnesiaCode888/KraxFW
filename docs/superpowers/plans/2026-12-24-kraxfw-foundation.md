# KraxFW Foundation Implementation Plan

1. **Project Config & Partitions**: `platformio.ini`, `partitions_8MB.csv`, `.gitignore`, `include/BoardConfig.hpp`.
2. **Core Layer (`src/core/`)**: `Types.hpp`, `RingBuffer.hpp`, `PowerMath.hpp`, `NavModel.hpp`, `Config.hpp`, `Logger.hpp`, `MemoryStats.hpp`.
3. **HAL Layer (`src/hal/`)**: `BoardPins.hpp`, `I2cBus`, `Display` (LovyanGFX ST7789V2), `Keyboard` (TCA8418 + `BtnG0`), `Power` (GPIO10 ADC + sleep), `SettingsStore` (NVS), `Peripherals` (BMI270/ES8311/SD/IR/RGB probes), `Hal` aggregate.
4. **UI Layer (`src/ui/`)**: `Theme.hpp`, `Layout.hpp`, `DirtyCanvas` (240x16 strip buffer), `Widgets` (`StatusBar`, `FooterHints`, `MenuList`, `Card`, `KeyValueRow`, `ProgressBar`, `ToggleRow`, `Badge`, `Toast`, `Icons`).
5. **Modules & Registry (`src/modules/`)**: `IModule.hpp`, `ModuleRegistry`, `StubModule`, `I2cScannerModule`, `KeyTesterModule`, `PowerInfoModule`, `SystemInfoModule`, `SettingsModule`.
6. **App Kernel (`src/app/`)**: `HomeView`, `CategoryView`, `AppKernel`, `src/main.cpp`.
7. **Verification**: Host/unit tests in `test/test_core/test_main.cpp`, `pio run -e cardputer-adv`, flash `COM3`, capture serial telemetry.
