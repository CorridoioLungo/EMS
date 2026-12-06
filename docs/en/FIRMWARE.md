# Firmware

[Italiano](../it/FIRMWARE.md)

ESP-IDF project in [`firmware/`](../../firmware). Plain C, no Arduino, no external components
beyond ESP-IDF. The comments in the sources are in Italian; every file starts with a short
description of what it does.

## Build and flash

You need [ESP-IDF v6.1](https://docs.espressif.com/projects/esp-idf/) (tested with v6.1.1, GCC 15)
and a USB **data** cable. On Windows, from PowerShell in the `firmware/` folder:

```powershell
. C:\esp\esp-idf\export.ps1
idf.py build
idf.py -p COM6 -b 230400 flash
idf.py -p COM6 monitor        # serial log, Ctrl+] to quit
```

On Linux/macOS: `. ~/esp/esp-idf/export.sh`, then the same commands with `/dev/ttyUSB0`.

- The USB converter of the KC868-A6 (CH340) loses data at 460800 baud: use 230400.
- After an update, reload the web page with Ctrl+F5.
- Erase settings, measured powers and WiFi network: `idf.py -p COM6 erase-flash`, then flash again.

### `secrets.h` (optional)

The home WiFi network is set from the phone ([INSTALLATION.md](INSTALLATION.md)). To pre-load a
network, or to use MQTT, copy `main/secrets.example.h` to `main/secrets.h` (ignored by git) and fill
it in. The network written there is used only until one has been saved from the `/wifi` page.
Without the file the build prints a note and uses placeholders.

### Build settings

`sdkconfig.defaults`: 4 MB flash, single large app partition, and 16 lwIP sockets (the web
server, the DNS of the WiFi setup and MQTT need more than the default 10).

## Modules (`firmware/main/`)

| File | What it does |
|---|---|
| `main.c` | boot order: settings, relays, display + boot animation, meters, controller, WiFi, MQTT, web server, pages; then publishes MQTT values every 5 s |
| `config.h` | pins, I2C addresses, relay count, Modbus IDs |
| `settings.c` | persistent parameters and outlet configuration in NVS |
| `modbus_rtu.c` | minimal Modbus RTU master on RS485 (UART2, IO27/IO14) |
| `meter.c` | reads the two SDM120M, or simulates them |
| `controller.c` | outlet control: priorities, probing and measuring, swap, shedding ([CONTROL.md](CONTROL.md)) |
| `relay.c` | relays through the PCF8574 (I2C 0x24) |
| `ssd1306.c` | basic OLED driver (init, text) |
| `ssd1306_fb.c` | sends a framebuffer, only the columns that changed |
| `boot_anim.c`, `boot_stages.c` | boot animation tied to the real boot stages ([DISPLAY.md](DISPLAY.md)) |
| `ui_pages.c` | rotating pages, action views and setup screen |
| `wifi.c` | home network in NVS, board network `EMS-xxxx` for the setup, DNS for the captive page, USER button |
| `webserver.c` | web pages and JSON API |
| `mqtt_manager.c` | MQTT client, only if `MQTT_BROKER_URI` is not empty |

The drawing code of `boot_anim.c` and `ui_pages.c` is plain C with no ESP-IDF dependency (the
FreeRTOS parts are under `#ifdef ESP_PLATFORM`), which is how the previews below can run on a PC.

## HTTP API

All on port 80, no authentication: keep the board on a trusted network.

| Method | Path | Use |
|---|---|---|
| GET | `/` | main page |
| GET | `/api/state` | everything as JSON: meters, controller, outlets, events, settings, simulation |
| POST | `/api/load` | outlet mode (`id`, `mode` = 0 AUTO / 1 OFF / 2 ON) |
| POST | `/api/load/forget` | forget an outlet's measured power (`id`) |
| POST | `/api/loads` | outlet configuration (`e1..e6` used, `n1..n6` names, `p1..p6` priorities) |
| POST | `/api/settings` | parameters (same names as in [USAGE.md](USAGE.md)) |
| POST | `/api/settings/reset` | parameters back to defaults |
| POST | `/api/sim` | simulation (`enabled`, `pv`, `house`, `w1..w6` load power, `i1..i6` draws nothing) |
| POST | `/api/meter_id` | change a meter's Modbus ID (`from`, `to`) |
| GET | `/wifi` | WiFi setup page |
| GET | `/api/wifi/status` | WiFi and setup state |
| GET | `/api/wifi/scan` | visible networks |
| POST | `/api/wifi` | save the home network (`ssid`, `pass`) and connect |

## MQTT and Home Assistant (optional)

The control works on its own, without MQTT. MQTT is turned on by setting `MQTT_BROKER_URI` in
`main/secrets.h` (e.g. `mqtt://192.168.1.10`); if it is empty, MQTT stays off.

Topics published every 5 s (base `ems/<device_id>/`, default `kc868_a6_001`):

| Topic | Unit |
|---|---|
| `sensor/grid_power` | W (positive import, negative export) |
| `sensor/pv_power` | W |
| `sensor/house_power` | W |
| `sensor/voltage` | V |
| `sensor/grid_import_kwh`, `sensor/grid_export_kwh`, `sensor/pv_kwh` | kWh |
| `relay/<n>/state` | ON / OFF |
| `status` | online / offline (last will) |

At start-up the discovery messages (`homeassistant/...`) are published, so the sensors appear in
Home Assistant by themselves. Relays 1–6 all belong to the outlet control and ignore MQTT
commands: modes are changed from the web page.

## OLED previews on a PC

[`tools/oled_preview`](../../tools/oled_preview) compiles the drawing code of the firmware for the
PC and turns the frames into GIF/PNG. See its [README](../../tools/oled_preview/README.md).

## Factory firmware backup

Before flashing for the first time you can save the original firmware of the board:

```powershell
python -m esptool --port COM6 -b 230400 read-flash 0 0x400000 backup\kc868a6_factory_4MB.bin
```

and restore it later with `write-flash 0 backup\kc868a6_factory_4MB.bin`. The `backup/` folder
is ignored by git.
