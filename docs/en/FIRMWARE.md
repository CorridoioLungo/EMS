# Firmware

[Italiano](../it/FIRMWARE.md)

ESP-IDF project in [`firmware/`](../../firmware). Plain C, no Arduino, no external components
beyond ESP-IDF. The firmware can be built in Italian or English (see below); the comments in the sources are in Italian; every file starts with a short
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

### Language: Italian or English

The firmware exists in two languages: display, web pages, events, error messages and the names
of the entities in Home Assistant. The language is chosen when building, and only that language
ends up in the firmware. The serial log stays in Italian.

- **Italian** (default): the commands above.
- **English**: build in a separate folder with the English settings:

```powershell
idf.py -B build_en -D SDKCONFIG=build_en/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.en" build
idf.py -B build_en -D SDKCONFIG=build_en/sdkconfig -p COM6 -b 230400 flash
```

You can also pick it with `idf.py menuconfig` → *EMS* → *Lingua / Language*. In the code every
text is written as `TR("italiano", "english")` ([`main/lang.h`](../../firmware/main/lang.h)): to
change a sentence, edit both. On the display a line holds 21 characters (14 next to the outlet
icon).

Changing language does not touch the saved settings: outlet names already saved (e.g. "Presa 1")
stay as they are; rename them from the web page.

### Build settings

`sdkconfig.defaults`: 4 MB flash, single large app partition, and 16 lwIP sockets (the web
server, the DNS of the WiFi setup and MQTT need more than the default 10).

## Modules (`firmware/main/`)

| File | What it does |
|---|---|
| `main.c` | boot order: settings, relays, display + boot animation, meters, controller, WiFi, MQTT, web server, pages; then calls the MQTT publisher once a second |
| `config.h` | pins, I2C addresses, relay count, Modbus IDs |
| `settings.c` | persistent parameters and outlet configuration in NVS |
| `modbus_rtu.c` | minimal Modbus RTU master on RS485 (UART2, IO27/IO14) |
| `meter.c` | reads the two meters (SDM120M or DAC1100 V2, recognised by itself), or simulates them |
| `controller.c` | outlet control: priorities, probing and measuring, swap, shedding ([CONTROL.md](CONTROL.md)) |
| `relay.c` | relays through the PCF8574 (I2C 0x24) |
| `ssd1306.c` | basic OLED driver (init, text) |
| `ssd1306_fb.c` | sends a framebuffer, only the columns that changed |
| `boot_anim.c`, `boot_stages.c` | boot animation tied to the real boot stages ([DISPLAY.md](DISPLAY.md)) |
| `ui_pages.c` | rotating pages, action views and setup screen; display on/off |
| `power_log.c` | outage history: heartbeat, outage detection at boot, time from the internet (SNTP) |
| `ds1307.c` | DS1307 clock of the board: time (UTC) and battery-backed RAM |
| `wifi.c` | home network in NVS, board network `EMS-xxxx` for the setup, DNS for the captive page, USER button |
| `webserver.c` | web pages and JSON API |
| `mqtt_manager.c` | MQTT client and Home Assistant discovery; broker set from the web page |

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
| POST | `/api/mqtt` | save the broker (`uri`, `user`, `pass`; without `pass` the password is kept) |
| POST | `/api/display` | display on (`on=1`) or off (`on=0`); saved |
| GET | `/api/power` | outage history and clock state |
| POST | `/api/power/clear` | clear the outage history |
| GET | `/ha/dashboard.yaml` | *Outlets* dashboard for Home Assistant, in the firmware's language |

## MQTT and Home Assistant (optional)

The control works on its own, without MQTT. To connect it to Home Assistant you need an MQTT broker
(e.g. the *Mosquitto broker* add-on) and the MQTT integration in Home Assistant.

**Setting the broker.** On the web page, card *MQTT / Home Assistant*: address
(`mqtt://192.168.1.10`, or `mqtts://` for TLS), user and password, then *Salva e collega*. The board
connects at once and shows *collegato* (*connected*) or the error (*broker non raggiungibile*:
unreachable; *utente o password rifiutati*: wrong user or password). An empty address turns MQTT
off. The values are saved in the board; `MQTT_BROKER_URI`, `MQTT_USERNAME` and `MQTT_PASSWORD` in
`main/secrets.h` are only used until a broker is saved from the page. The password never leaves
the board: the page only shows whether one is set.

**What appears in Home Assistant.** With the broker connected the board publishes the discovery
messages (`homeassistant/<type>/<id>/<object>/config`, retained) and a device *EMS KC868-A6*
appears by itself, with a link to the web page:

| Entity | Type | Notes |
|---|---|---|
| Potenza rete, Potenza FV, Consumo casa | sensor, W | grid positive = import |
| Tensione rete | sensor, V | once a minute, at once if it changes by 3 V or more |
| Energia prelevata, Energia immessa, Energia prodotta | sensor, kWh | `total_increasing`: usable in the Energy dashboard |
| Stato, Ultimo evento | sensor | text of the control state and of the last event |
| Distacco, Problema misure | binary_sensor | load shedding in progress; meters not read |
| *&lt;outlet&gt;* modalità | select | AUTO / OFF / ON, changes the outlet mode |
| *&lt;outlet&gt;* accesa | binary_sensor | relay closed |
| *&lt;outlet&gt;* stato | sensor | non usata, in prova, in misura, accesa, non assorbe, spenta, spenta, pronta tra N min (minimum off time) |
| *&lt;outlet&gt;* potenza | sensor, W | measured power, 0 until measured |
| *&lt;outlet&gt;* pronta tra | sensor, min | minutes before the switched-off outlet can switch on again (minimum off time), 0 = ready |
| *&lt;outlet&gt;* rimisura | button | forgets the measured power |
| *&lt;outlet&gt;* usata | switch | same as *Used* on the web page (*configuration*) |
| *&lt;outlet&gt;* nascosta | switch | hides it in the *Prese* dashboard; only for Home Assistant (*configuration*) |
| *&lt;outlet&gt;* nome | text | outlet name, max 19 bytes (*configuration*) |
| *&lt;outlet&gt;* priorità | number | 1–6, 1 = most important (*configuration*) |
| the 9 control parameters | number | in the *configuration* section; same limits as the web page |
| Display | switch | turns the display on or off |
| Ultimo blackout, Fine ultimo blackout | sensor, timestamp | start and end of the last power outage |
| Durata ultimo blackout | sensor, s | its duration |
| Blackout registrati | sensor | outages in the history (*diagnostic*) |

All 6 outlets appear, including unused ones, with their name. Entity IDs are fixed
(`select.ems_kc868_a6_presa_1_modalita`, `switch.ems_kc868_a6_presa_1_usata`, … up to
`…_presa_6_…`), the same in Italian and English and the same as the ESPHome version
([ESPHOME.md](ESPHOME.md)), and do not change when an outlet is renamed. Home Assistant assigns
them when the entity first appears: an existing device with the old IDs (`select.ems_load1_mode`…)
keeps them until it is removed from the MQTT integration. A ready-made dashboard with all the outlets is in
[`tools/home_assistant`](../../tools/home_assistant). The direction of the meters (`grid_sign`, `pv_sign`) is changed only from the web
page.

**Topics** (base `ems/<id>/`, where `<id>` is `ems_` followed by the last 6 hex digits of the
board's MAC, shown on the web page):

| Topic | Direction | Content |
|---|---|---|
| `status` | board → | `online` / `offline` (last will, retained) |
| `sensor/<name>` | board → | number, every 5 s (`voltage` every minute): `grid_power`, `pv_power`, `house_power`, `voltage`, `grid_import_kwh`, `grid_export_kwh`, `pv_kwh` |
| `ctrl` | board → | JSON `{"status","event","shedding","measure"}`, when it changes |
| `load/<n>` | board → | JSON `{"mode","on","state","power","enabled","hidden","name","priority"}` for outlet n (1–6), when it changes |
| `params` | board → | JSON with all parameters, when it changes |
| `load/<n>/mode/set` | → board | `AUTO`, `OFF` or `ON` |
| `load/<n>/forget` | → board | any payload: measure the outlet again |
| `load/<n>/enabled/set` | → board | `ON` or `OFF`: outlet used or not |
| `load/<n>/hidden/set` | → board | `ON` or `OFF`: hidden in the HA dashboard |
| `load/<n>/name/set` | → board | new name (characters `" \ < > &` become spaces) |
| `load/<n>/priority/set` | → board | `1` to `6` |
| `param/<key>/set` | → board | new value (e.g. `param/margin_w/set` → `250`); out-of-range values are ignored |
| `power` | board → | JSON `{"count","start","end","duration_s","start_approx_s","rtc","time_valid"}`, times in ISO UTC, `null` if unknown |
| `display` | board → | `ON` / `OFF` |
| `display/set` | → board | `ON` or `OFF` |

When a meter is missing, its powers (and the house load) become `None`, i.e. *unknown* in Home
Assistant, instead of staying at the last value; energies stay at the last value. Everything is also republished every 5 minutes and at each reconnection.

## Power outage history

The board records **when the power went off and when it came back** (the last 20 outages). It
uses the DS1307 clock on the board, with or without its CR1220 coin cell, and the time from the
internet (SNTP, `pool.ntp.org`).

1. **Time.** As soon as there is internet the board takes the time and writes it into the DS1307.
   At power-up, if the DS1307 is still counting (coin cell present), the time is valid at once.
2. **Heartbeat.** While the time is valid the board notes "alive at …" every 10 s in the RAM of the
   DS1307 (backed by the coin cell, no wear) and, until the coin cell has proved itself, every
   60 s in NVS (about 1440 writes a day: negligible wear).
3. **At boot**, if the reason is power-on or brown-out, it was an outage: start = last heartbeat,
   end = boot time (at once with the coin cell; without it as soon as the internet time arrives).
   Software restarts, crashes and watchdog resets are not outages.

| Situation | Start | End |
|---|---|---|
| Coin cell present and working | ±10 s | exact, at once |
| No coin cell, internet when power returns | ±60 s | exact, when the time arrives |
| No coin cell and no internet | ±60 s | "waiting for the time" until the internet is back |

- The coin cell counts as working only after the clock kept time for at least 2 minutes with the
  board off: the reset button and flashing over USB are also "power-ups", but the DS1307 stays
  powered by the board and keeps counting even without a cell.
- Reset button and flashing are recorded as outages of a few seconds; clear them from the web page.
- Times are stored in UTC; the display shows Italian time with daylight saving (`POWER_LOG_TZ` in
  `power_log.h`), the web page the phone's time.
- Without a coin cell the DS1307 datasheet asks for VBAT to be tied to ground; if it is left
  open the chip may not answer and the page shows "clock not found". The history still works,
  using NVS.

Where it shows: page **BLACKOUT** on the display (only if there is at least one outage), section
*Blackout* on the web page, sensors in Home Assistant. The module was written separately; its logic and
a simulation of many boots are tested on a PC ([`tools/power_log_test`](../../tools/power_log_test)).
Tested on the board: DS1307 (0x68), internet time, resets, and a real outage of a few minutes.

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
