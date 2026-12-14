# Wayne RF permanent gateway deployment plan
Checkpoint: 2026-12-13. User approved controller allocation and proposed pinouts. Planning only; no soldering, build, flash, MQTT changes or production deployment authorized in this session.

## Allocation
- ShopShell / ShopDell ESP32 (classic ESP32, esp32dev): two shop Big Ass Fans, using UU2022 and WayneFan32.
- Well Room ESP32-S3-WROOM-1-N16R8 (OSOYOO breakout, 16MB flash / 8MB OPI PSRAM): dining room and playroom MLSK17L via WayneFan32.
- Existing LILYGO WS69/Artika gateway stays unchanged. Local MQTT to RTR/Home Assistant/Wayne Voice after TX validation.

## Approved wiring (signal names, not connector order)
| CC1101 | ShopShell | Well Room |
|---|---|---|
| VCC | 3.3 V | 3.3 V |
| GND | GND | GND |
| SCK | GPIO18 | GPIO12 |
| MISO | GPIO19 | GPIO13 |
| MOSI | GPIO23 | GPIO11 |
| CSN | GPIO22 | GPIO10 |
| GDO0 | GPIO4 | GPIO15 |
| GDO2 (optional RX/status) | GPIO34 input only | GPIO16 |

Use 433 MHz CC1101, 3.3 V logic and supply, common ground, short SPI leads, local 100 nF + 10 uF supply bypass. Confirm module silkscreen pin order, actual free breakout terminals, regulator headroom and antenna clearance before powering. Never use 5 V. Keep radio/antenna clear of pressure ADC wiring and metal obstructions. Proposed GPIOs verified against current sources, not physical continuity. Do not relocate existing sensor wiring.

## ShopShell implementation
Repo C:\ShopShell-ESP32\ShopShell_ViewSonic_Klipsch on ShopDell; branch feature/viewsonic-reliability-v3.4, baseline d7d87af. PlatformIO espressif32@6.12.0 / esp32dev.
Existing UART2 GPIO16 RX / 17 TX (Extron); GPIO25 wired Klipsch NEC TX uses RMT channel 0, one memory block; GPIO26 optional optical IR RX; GPIO2 LED if enabled; GPIO1/3 UART console. GPIO21/27/32/33 former HDMI reservations not driven; leave unchanged. CS22 avoids strapping CS pin. GPIO4 is a proposed data pin; confirm boot behavior with radio connected. GPIO34 input only, no internal pull-up/down, suitable for GDO2 output from radio only.
Proposed RF TX RMT channel 4, four memory blocks (4–7) distinct from Klipsch channel 0; verify against actual library/driver allocation at integration. No blocking transmit in HTTP/MQTT handlers. Retain ViewSonic control, Extron serial, Klipsch, shutdown/cancel, OTA, Wi-Fi and diagnostics.
Devices: shop no-light UU2022 ID 0xFFA562 (14 buttons captured, pairing excluded); shop light WayneFan32 ID 0x31B9, 15 actions including two-packet 4h timer; preserve ordered sequence behavior. Both TX pending.

## Well Room implementation
Repo C:\Users\joshu\Documents\PlatformIO\Projects\ESP32-Pressure-Transducer---100-PSI on UNICORN, main baseline 734ddb4; esp32-s3-devkitc-1, qio_opi, OTA esp32-well-room.local / reserved 192.168.86.31. Local source v0.3.2 provisional calibration; deployed version not confirmed here.
Preserve GPIO4/5 ADC1 upstream/downstream pressure, GPIO6/7 flow pulse interrupts (including reserved meter 2), native USB GPIO19/20, I2C future GPIO8/9. Avoid boot straps and GPIO35–37 octal PSRAM reservations. Do not assume classic ESP32 RMT channel layout on S3: select supported S3 TX channel/memory/driver after checking installed Arduino/IDF version; waveform can be represented as 33 RMT items per frame with high/low pair. Retain 40 Hz nominal pressure sampling, adaptive publication, MQTT discovery, raw counts and NVS checkpoints, OTA callbacks. No RF operation may block sampling or flow ISRs; measure sample counts/timing and ADC noise before/after; RF init/failure must not interrupt water telemetry. No pump control.
Devices: dining MLSK17L ID 0x562F, prefix 0x50, timing 257/752/7998 us (17/17 captured); playroom ID 0x2624, prefix 0x60, timing 256/751/7967 us (6/6 spot checks, 11 inferred). Both TX pending.

## Firmware sequence and acceptance gates
1. First integrate and compile bench v0.4.0 with existing artika.h, uu2022.h, wayne_fan32.h, common device select/send interface, independent counters per address, bounded nonblocking hardware-timed TX, safe explicit commands, configurable tested repeat/power, return RX, diagnostics and OTA. Current bench is RX-only; no TX tested on these four fans.
2. Physically validate each of four fans: correct room only, all ordinary controls, repeat/sequence policy, shop 4h ordered packets, toggle/off semantics, brightness short/hold and CCT, inferred playroom actions; do not pair or send undocumented commands. Compare scope/capture waveform and test range from intended locations.
3. Create isolated feature branches and checkpoint baseline builds/configs; share protocol headers with pinned provenance, retain old library compatibility; compile for each board. Verify pin and RMT resource maps, CS idle high, no automatic RF on boot/reconnect, fault isolation, watchdog/queue bounds. RF commands explicitly addressed and validated; do not replay retained MQTT commands. Keep OTA auth and secrets local.
4. Install radio with power off, verify supply and continuity, then test initialization with RX/TX disabled until intentional test. Bench/USB or staged OTA only with explicit approval; retain rollback artifacts and NVS.
5. Add local MQTT command/ack/availability for separate logical RF gateway and individual fan devices; define topic schema later, do not change water/ShopShell existing topics. ACK means RF sent, not confirmed fan state; no invented feedback. Integrate HA/Wayne Voice after physical tests. Verify independent operation and no cross-activation.
6. Regression: ShopShell ViewSonic, Extron, Klipsch simultaneous RF, shutdown cancellation, OTA; Well Room pressure sample timing/noise, flow pulses/totals/persistence, adaptive telemetry, reconnect/OTA; verify RF fail/disconnect leaves existing functions healthy. Test real coverage and sustained operation before calling complete.

## Source evidence
UNICORN PlatformIO project wayne-rf-engineering-bench: include/uu2022.h, include/wayne_fan32.h, docs/UU2022.md, docs/SHOP_FAN_LIGHT.md, docs/MLSK17L.md, docs/MLSK17L_PLAYROOM.md and archived captures. WayneFan32: 2162 valid frames and 194 compile-time captured vectors, no checksum conflicts; physical TX outstanding. Existing Artika control physically verified.
Status: PLAN LOCKED / hardware installation and firmware implementation pending.

## 2026-12-13 — ShopShell v3.5 RF commissioning build
User reported CC1101 soldered/wired to ShopShell. Created local branch feature/shop-rf-console-v3.5 from d7d87af (v3.4). Added ShopRf.cpp/.h, ShopRfPage.h, exact bench protocol headers uu2022.h and wayne_fan32.h. RF GPIOs SCK18 MISO19 MOSI23 CS22 GDO0 4 GDO2 34. RF RMT channel 4, four memory blocks; existing Klipsch channel 0 untouched. Local SmartRC CC1101 v2.5.7 fork retains source/license; eight SPI-ready waits bounded to 5 ms with latched fault. Actual radio fault behavior and RMT coexistence still require hardware validation. No automatic RF sends on boot/reconnect; POST /rf/send requires X-Wayne-RF: 1 (not authentication; trusted LAN only), accepts only captured shop commands. /rf/console serves responsive UI with both fan catalogs (14+15 commands), power/repeats/counter controls, transmission completion, physical pass/fail/indeterminate, browser-local log and JSON export. Existing display and Extron buttons and Klipsch remote link; shutdown intentionally excluded from test UI, API preserved. Fan RF MQTT/HA command integration deferred until physical commissioning. Defaults 0 dBm, 8 repeats, Fan32 counter 4 on boot; counter RAM-only. Timer 4h on light fan uses two packet groups; delayed expiry needs separate observation. RF completion does not establish fan state. No raw receive capture in this console.
Build esp32dev on ShopDell SUCCESS, RAM 53680/327680 (16.4%), flash 970645/1310720 (74.1%). Binary .pio/build/esp32dev/firmware.bin, 977216 bytes, SHA256 28FC06AD4CF3A1F18D4104F5871398FC0BFD43628A944DB4DE6B7CB2AAD93903. Five source regression scripts pass after correcting preexisting stale v3.3 version/renamed standby variable assertions; JS node --check passes. Live GET /health at 192.168.86.42 still v3.4, MQTT connected. No firmware upload, RF transmission, shutdown or deployment performed. Local source changes not committed or pushed. No USB ESP32 port observed (COM1 only). Next: attach USB if using wired upload or explicitly authorize OTA; preserve rollback baseline. Verify radio ready, health and existing APIs, then http://192.168.86.42/rf/console. Test each fan speed and power/light individually, confirm non-target fan unchanged; export physical log, test range and timer expiry, test existing system functions, then consider HA/MQTT integration.

## OTA commissioning checkpoint — 2026-12-13 18:23 MST
User explicitly authorized deployment. Preflight confirmed running v3.4 healthy, MQTT connected, prepared binary 977216 bytes SHA256 28FC06AD4CF3A1F18D4104F5871398FC0BFD43628A944DB4DE6B7CB2AAD93903. First espota invitation timed out; no image transferred and health unchanged. Second attempt bound host 192.168.86.34 (ShopDell Wi-Fi) to target 192.168.86.42 port 3232, completed Result OK, exit 0. Post-reboot v3.5-rf-test verified, MQTT connected, Wi-Fi RSSI -46/-47 dBm, audio bootstrap complete with 71 Klipsch commands and queue empty, RF CC1101 ready version 0x14, 433.92 MHz, idle, counter 4, tx_id 0 (no RF emitted by commissioning), 14+15 command catalog, console HTTP 200 8291 bytes. Extron read-only status confirmed input 1; ViewSonic input query acknowledged DP with signal, 39 ms total. Uptime advanced 19.5 to 31.6 seconds. No fan commands or shutdown issued. Physical fan response, range, and actual RF/Klipsch coexistence remain unverified. Next: open http://192.168.86.42/rf/console and validate individual fan commands, export observations. Source changes remain local, not committed/pushed.
