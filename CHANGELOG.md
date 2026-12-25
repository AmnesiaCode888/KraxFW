# Changelog

## v0.2.2 — 2026-12-26

### Безопасность и надёжность
- **KraxVM `permMask` и паритет с эмулятором**: проверка прав перед каждым сисколлом (`"Perm denied"` / `"Bad syscall"`), итеративный GC `markLive()`, явная ошибка `"Str pool full"`, UTF-8 codepoint `str.sub`, канонический порядок аргументов `gfx.text`, цвета `gfx.bar`/`gfx.qr`, `ir.sony` под `SIRC12`/`SIRC15`, многобайтовый `i2c.read`.
- **Телеметрия нагрузки Cardputer-Adv**: живой индикатор `CPU% KB` в статус-баре, карточка `CPU Load` в `System Info`, живой чип `VM XX%` в `Add-ons` и поля `cpu_pct`/`vm_load_pct` в USB `hello`.
- **Защита `WebPortal` и `USB-C v2`**: случайный 8-символьный WPA2-пароль на сессию в AP-портале, проверка same-origin на `POST`, лимит `Content-Length`, обязательный `sha256` для `ota_begin`, обязательный `crc32` для `addon_commit`, строгая проверка base64 padding в `JsonMini`.
- **Реорганизация и CI**: язык `krax-lang` вынесен в публичный сабмодуль `lang/` (`Kraxapp/krax-lang`), добавлены `AGENTS.md`, `[env:native]`, нативные C++ тесты `JsonMini`/`KbcFormat` и GitHub Actions CI.

## v0.2.1 — 2026-12-25

- Лимит газа `KraxVM` увеличен до `48 000` опкодов/хук, `DisplayList` расширен до `128` команд.
- Добавлена поддержка USB-отладчика `KraxVM` (`debug` сессии и брейкпоинты).

## v0.2 — 2026-12-25

### Добавлено
- **KraxVM (`KBC1`)**: стековая виртуальная машина для `.kbc` байткода (до 32 КБ), 44 опкода `0x00..0x2B`, системные вызовы `0x0001..0x006D` (экран, удержанный `DisplayList` на 96 команд, QR, NeoPixel LED, аудио/микрофон ES8311, ИК, IMU, питание, `store` в LittleFS, GPIO/I2C, Wi-Fi, BLE, HID).
- **AddonsModule**: новый лаунчер `/addons/*.kbc` и `.lua` на `ui::Screen`, просмотр метаданных, выход удержанием `G0`/`Esc`, автозапуск слага по USB (`addon_run`).
- **BMI270 IMU**: ленивый I2C-драйвер (`0x69`) с 328-байтным конфигом Bosch, ускорением ±4g, гироскопом ±2000 °/с, `pitch`/`roll`.
- **USB-C протокол v2 и zero-button USB-OTA**: `JsonMini`, потоковая загрузка аддонов чанками до 1024 Б с CRC32 и обновление прошивки через `esp_ota_ops` + `mbedtls_sha256` без нажатия `G0`.

### Исправлено
- **LittleFS (`littlefs_mount_failed`)**: добавлен `ensureLittleFsMounted()` ([src/core/LittleFsMount.hpp](src/core/LittleFsMount.hpp)), использующий реальную метку раздела `"littlefs"` из `partitions_8MB.csv` (с fallback на `"spiffs"`), и подключён во всех модулях (`UsbProvisioner`, `AddonsModule`, `DuckyMacroModule`, `WebPortalModule`, `KraxVm`, `KraxVmBridge`).
- **Wi-Fi**: переработка сканирования, обработки `WIFI_EVENT_SCAN_DONE`, сортировки по RSSI, отмены/повтора подключения и открытых сетей.
- Устранены предупреждения компилятора в `src/` (`-Wformat-truncation` в `KraxVmBridge.cpp`).

### Удалено и оптимизировано
- Полностью удалены `CloudService`, `CloudModule`, `AgentModule` и фоновый TLS/HTTP-поллинг (`WiFiClientSecure`/`HTTPClient`).
- В `platformio.ini` исправлен макрос отключения NimBLE Central (`CONFIG_BT_NIMBLE_ROLE_CENTRAL_DISABLED`), настроены `ATT_PREFERRED_MTU=64`, `MAX_CCCDS=4`, `MSYS1_BLOCK_COUNT=8`.
- Стек `loopTask` уменьшен с `8192` до `6144` Б (-2 КБ DRAM).
- HTML веб-портала сжат в `gzip` (`PROGMEM`).
- Размер `firmware.bin`: **1 439 904 Б** (было 1 580 592 Б, **-140 688 Б**), Flash **45.8%**, статическая RAM **25.6%** (`83 812 Б`).

## v0.1

- Первый публичный релиз `KraxFW` для M5Stack Cardputer-Adv (HID Remote, Wi-Fi/BLE-сканеры, ИК-пульт, системные утилиты).
