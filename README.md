# KraxFW — M5Stack Cardputer-Adv

[![Release](https://img.shields.io/badge/release-v0.2.2-233df0?style=flat-square)](https://github.com/Kraxapp/KraxFW/releases/latest)
[![Platform](https://img.shields.io/badge/MCU-ESP32--S3FN8%20(8MB%20Flash)-222?style=flat-square)](https://docs.m5stack.com/en/core/Cardputer-Adv)
[![KraxVM](https://img.shields.io/badge/lang-krax--lang-233df0?style=flat-square)](https://github.com/Kraxapp/krax-lang)
[![Web Flasher](https://img.shields.io/badge/krax.app-Web%20Flasher%20%26%20Docs-22cc88?style=flat-square)](https://krax.app/flash)
[![License](https://img.shields.io/badge/license-PolyForm%20NC%201.0-555?style=flat-square)](LICENSE)

Быстрая модульная **USB-first** прошивка для **M5Stack Cardputer-Adv** (`Stamp-S3A` / `ESP32-S3FN8`, 240 МГц, 8 МБ Flash, 0 PSRAM) с встроенным байткод-рантаймом **`KraxVM` (`KBC1`)**, реальным драйвером **`BMI270` IMU**, обновлением по кабелю **`USB-OTA` без кнопки `G0`**, Wi-Fi/BLE/LAN-инструментами, ИК-пультом, USB/BLE HID-пультом и веб-студией [krax.app](https://krax.app).

![KraxFW on M5Stack Cardputer-Adv](docs/launcher/social-preview.png)

> **Ссылки:** [Установить из браузера (krax.app/flash)](https://krax.app/flash) · [Документация KraxVM и песочница .kbc](https://krax.app/docs) · [krax-lang](https://github.com/Kraxapp/krax-lang) · [USB-C синхронизация и OTA](https://krax.app/app/devices) · [Релизы](https://github.com/Kraxapp/KraxFW/releases) · [CHANGELOG](CHANGELOG.md) · [AGENTS.md](AGENTS.md) · [Лицензия](#лицензия)

---

## Что нового в KraxFW `v0.2.2`

- **USB-first архитектура:** полностью убрана фоновая облачная синхронизация (`CloudService`, `CloudModule`, `AgentModule`, постоянный TLS/HTTP-поллинг) — прошивка не тратит RAM и батарею на сеть в фоне.
- **Виртуальная машина `KraxVM` (`KBC1`):** компактные аддоны до **32 КБ** в `/addons/*.kbc`, 44 опкода `0x00..0x2B`, системные вызовы `0x0001..0x006D`, удержанный `DisplayList` (128 команд), QR-рендеринг, gas-лимит `48000` на хук, `permMask`-проверка прав, живой индикатор `VM%` и выход удержанием `G0` / `Esc`. Исходный код языка и компилятора вынесен в сабмодуль [`lang/`](https://github.com/Kraxapp/krax-lang).
- **Реальный IMU `BMI270`:** ленивый I2C-драйвер (`0x69`) с официальным конфигом Bosch (328 Б), акселерометром ±4g, гироскопом ±2000 °/с и расчётом `pitch`/`roll`.
- **Zero-button `USB-OTA`:** протокол USB-C CDC v2 (`JsonMini` + CRC32 + SHA-256 + `esp_ota_ops`) позволяет обновлять прошивку и заливать `.kbc`-аддоны прямо из браузера на `https://krax.app/app/devices` без зажатия `G0`.
- **Фикс монтирования `LittleFS`:** общий хелпер `ensureLittleFsMounted()` в [LittleFsMount.hpp](src/core/LittleFsMount.hpp) использует реальную метку раздела `"littlefs"` из [partitions_8MB.csv](partitions_8MB.csv) с fallback на `"spiffs"` для стоковых таблиц разделов.
- **Оптимизация Flash и RAM:** NimBLE Central отключён корректным макросом `CONFIG_BT_NIMBLE_ROLE_CENTRAL_DISABLED`, `ATT_PREFERRED_MTU=64`, стек `loopTask` снижен `8192 → 6144` Б, таблицы тем/профилей переведены в `inline constexpr`, веб-портал сжат `gzip` в `PROGMEM`.

### Память и размер образа (`cardputer-adv`)

| Метрика | `0.2.7` (до переработки) | **`0.2` (текущий релиз)** | Изменение |
| --- | ---: | ---: | ---: |
| `firmware.bin` | 1 580 592 Б | **1 439 904 Б** | **-140 688 Б (-137.4 КиБ)** |
| Flash (`app0`, 3 МБ) | 50.25% | **45.8%** (1 439 493 Б) | **-4.45%** |
| Статическая RAM (`data + bss`) | 84 756 Б | **83 812 Б** (25.6%) | **-944 Б** + -2 048 Б стек `loopTask` |

---

## Быстрая установка

### Способ 1 — Из браузера (рекомендуется)
1. Открой **[https://krax.app/flash](https://krax.app/flash)** в Chrome / Edge.
2. Зажми **`G0`** на Cardputer-Adv и подключи USB-C.
3. Выбери порт `USB JTAG/serial debug unit` и нажми **«Начать установку»**.
4. После первой установки `v0.2` дальнейшие обновления прошивки и загрузка `.kbc`-аддонов работают **без кнопки `G0`** через **[https://krax.app/app/devices](https://krax.app/app/devices)**.

### Способ 2 — `esptool` из готового релиза
Скачай 4 бинарника из [Releases v0.2.2](https://github.com/Kraxapp/KraxFW/releases/tag/v0.2.2):

```bash
esptool.py --chip esp32s3 --baud 460800 write_flash \
  0x0     bootloader.bin \
  0x8000  partitions.bin \
  0xe000  boot_app0.bin \
  0x10000 firmware.bin
```

| Файл | Смещение | Размер |
| --- | --- | ---: |
| `bootloader.bin` | `0x0` | 15 104 Б |
| `partitions.bin` | `0x8000` | 3 072 Б |
| `boot_app0.bin` | `0xe000` | 8 192 Б |
| `firmware.bin` | `0x10000` | 1 439 904 Б |

---

## Сборка из исходников

Требуется [PlatformIO](https://platformio.org/) (CLI или расширение VS Code), цель `cardputer-adv` (`ESP32-S3FN8`, 8 МБ Flash, 0 PSRAM):

```bash
# Сборка прошивки
pio run -e cardputer-adv

# Прошивка по USB-C и монитор
pio run -e cardputer-adv -t upload -t monitor
```

### Таблица разделов ([partitions_8MB.csv](partitions_8MB.csv))

| Имя | Тип / Подтип | Смещение | Размер | Назначение |
| --- | --- | --- | --- | --- |
| `nvs` | `data / nvs` | `0x9000` | 20 КБ | Настройки, темы, Wi-Fi |
| `otadata` | `data / ota` | `0xE000` | 8 КБ | Выбор активного OTA-слота |
| `app0` | `app / ota_0` | `0x10000` | 3 МБ | Основной слот прошивки |
| `app1` | `app / ota_1` | `0x310000` | 3 МБ | Слот для `USB-OTA` |
| `littlefs` | `data / spiffs` | `0x610000` | 1.875 МБ | `/addons/*.kbc`, `/addons/*.kv`, `/ducky/` |
| `coredump` | `data / coredump` | `0x7F0000` | 64 КБ | Дампы сбоев |

---

## Модули и функции

- **Аддоны `KraxVM` (`/addons/`):** запуск `.kbc`-байткода и просмотр `.lua`, инспекция заголовков, постоянное хранилище `store.get/set` в LittleFS и автозапуск по USB-C. Писать аддоны можно на **KraxLua** или нативно на **KraxASM** (`@mode kasm` + `.hex`) в документации [krax.app/docs](https://krax.app/docs).
- **Wi-Fi Suite:** сканер сетей (с прокруткой, сортировкой по RSSI и сохранением), карта каналов 1–13, график RSSI, LAN-сканер, точка доступа / веб-портал настройки (`gzip` HTML) и быстрая настройка Wi-Fi по клавише **`W`**.
- **BLE Suite (`NimBLE-Arduino`):** сканер, радар сигнала, статистика окружения, наушники/медиа.
- **Пульт ПК (USB / BLE HID `Krax-Remote`):** профили Windows / macOS / Linux, панели Media, Mouse, Slides, Web, Edit, Desk, Classic, Favorites, PC Lab, DuckyScript-макросы из LittleFS и опциональный компаньон [KraxDesk](tools/KraxDesk/KraxDesk.cs).
- **Signals (ИК `GPIO44`):** `TV Off`, пульты Samsung / LG / Sony / Toshiba, LED-ленты NEC и кастомный HEX-код.
- **System & Hardware:** `Settings` (12 тем включая светлую, 4 стиля главного экрана, яркость, автосон), `Power Info`, `System Info`, `RGB LED` (`WS2812` на `GPIO21`), `Mic Spectrum` (`ES8311`), `QR Tool`, `I2C Scanner` (`G8/G9` + Grove `G2/G1`), `Key Tester`.

---

## Протокол USB-C v2 (NDJSON over CDC)

Обмен по последовательному порту (115200+, `DTR=true`, буфер строки 2 КБ, чанки до 1024 Б, IEEE 802.3 CRC32):

- `hello` — версия, `hw_uid`, свободная куча, `fs_total`/`fs_used`, статус Wi-Fi, флаги `supports_usb_ota` и `supports_kbc`.
- `wifi_list` / `wifi_set` / `wifi_del` / `wifi_scan` — управление Wi-Fi по проводу.
- `addon_list` (по 8 записей) / `addon_begin` / `addon_chunk` / `addon_commit` / `addon_del` / `addon_run` — загрузка и запуск `.kbc`/`.lua`.
- `ota_begin` / `ota_chunk` / `ota_commit` / `ota_abort` — обновление прошивки через `esp_ota_ops` + `mbedtls_sha256` + перезагрузка.
- `reboot_bootloader` — программный вход в загрузчик ROM.

Подробная спецификация: [krax.app/docs](https://krax.app/docs).

---

## Структура репозитория

- `src/app/` — `AppKernel`, `HomeView`, `CategoryView`.
- `src/core/` — `LittleFsMount`, `UsbProvisioner`, `JsonMini`, `Config`, `RingBuffer`, `MemoryStats`, `Logger`.
- `src/hal/` — `BoardPins`, `I2cBus`, `Imu` (`BMI270`), `Display` (`ST7789V2`), `Keyboard` (`TCA8418`), `Audio` (`ES8311`), `IrTx`, `HidRemote`, `Power`, `SettingsStore`, `WifiCredsStore`.
- `src/vm/` — `KbcFormat`, `KraxVm`, `KraxVmBridge` (`0x0001..0x006D`).
- `src/ui/` — темы, `UiProfile`, `Screen`, `Components`, `DirtyCanvas`, иконки и шрифты.
- `src/services/` — `NetService`, `SettingsService`, `PowerService`, `BleSpoofService`, `WifiSpoofService`, `ServiceHub`.
- `src/modules/` — `addons`, `wifi`, `ble`, `finder`, `remote`, `signals`, `system`.
- `tools/KraxDesk/` — опциональный компаньон для Windows.
- `docs/launcher/` — превью экранов и интерактивные демо ([sigil.html](docs/launcher/sigil.html), [hack.html](docs/launcher/hack.html)).

---

## Безопасность и заметки

- Сохранённые пароли Wi-Fi в `WifiCredsStore` хранятся в NVS в бинарном виде без шифрования флеш-памяти по умолчанию.
- Прошивка предназначена исключительно для личного, образовательного и авторизованного использования на собственном оборудовании и сетях.

## Лицензия

Исходный код доступен для **некоммерческого** использования и форков по лицензии [PolyForm Noncommercial License 1.0.0](https://polyformproject.org/licenses/noncommercial/1.0.0/) — см. [LICENSE](LICENSE). Коммерческое использование, перепродажа и распространение в коммерческих продуктах требуют письменного разрешения автора.
