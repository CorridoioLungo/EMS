# EMS – a DIY solar surplus manager on a Kincony KC868-A6

**English** · [Italiano](README.it.md)

<p align="center">
  <img src="docs/images/oled_boot.gif" width="420" alt="Boot animation on the OLED: the EMS battery charges one letter per boot stage">
</p>

A small ESP32 board in the electrical panel that sends your **solar surplus** to up to
**6 outlets** (water heaters, a dehumidifier, an e-bike charger…) instead of exporting it to the grid,
in the priority order you choose, and that **never trips the main meter**: if the house draws too
much, it disconnects the least important outlet within 2 seconds.

You don't need to tell it what is plugged in or how much power it draws: the board **tries each
outlet, measures its real power** and from then on knows when it fits.

**Two firmwares, your choice**, with the same features, the same display and the same Home
Assistant dashboard:

| | ESP-IDF (`firmware/`) | ESPHome (`esphome/`) |
|---|---|---|
| Home Assistant | **MQTT**, optional, with discovery | **ESPHome native API** |
| Extra | own web page, simulation, power outage history, WiFi setup from the phone | **battery** (SOC and power from Home Assistant), updates from the ESPHome add-on |
| Docs | [FIRMWARE](docs/en/FIRMWARE.md) | [ESPHOME](docs/en/ESPHOME.md) |

Both work without Home Assistant too: the outlet control runs entirely on the board.

> **Who wrote this.** All the firmware, documentation, OLED animations, preview tools and
> screenshots in this repository were written by **Claude**, Anthropic's AI model, working through
> [Claude Code](https://claude.com/claude-code). The maintainer described what the system should
> do, tested every version on the real board and does the electrical installation. Commits carry a
> `Co-Authored-By: Claude` line. Read the code with that in mind: it has been tested on one
> installation, not reviewed by an electrician or a second developer.

## What it looks like

| Web page (served by the board) | WiFi setup from the phone |
|---|---|
| <img src="docs/images/web_ui.png" width="480" alt="Web page: grid, PV and house power, outlets, events"> | <img src="docs/images/web_wifi_setup.png" width="300" alt="WiFi setup page with the list of networks"> |

The OLED shows rotating pages (power flows, outlets, one page per outlet, device status) and
switches to a live view whenever the controller is about to do something:

| Rotating pages | Live actions |
|---|---|
| <img src="docs/images/oled_pages.gif" width="380" alt="Rotating OLED pages"> | <img src="docs/images/oled_actions.gif" width="380" alt="OLED action views: switching on, measuring, switching off, load shedding, swap"> |

More pictures in [docs/en/DISPLAY.md](docs/en/DISPLAY.md). Screenshots were taken in
simulation mode; the network names on them are made up.

## Features

- **Measurement**: 2 × energy meters on RS485/Modbus (grid and PV), Eastron SDM120M or DAC1100 V2,
  recognised by themselves. Real active
  power, import and export separated, nothing to calibrate.
- **6 outlets by priority**, each one AUTO / OFF / ON from the web page.
- **Self-learned power**: each outlet is tried once and measured (median of 60 samples against a
  baseline taken before switching). An outlet that draws nothing (empty, appliance off, water
  heater already hot) is recognised and retried 30 minutes later.
- **Priority swap**: if a more important outlet fits only by switching off less important ones,
  the board swaps them.
- **Load shedding**: above 2900 W of import (3 kW contract) the least important outlet is cut within
  2 s, manual ON outlets included.
- **Anti-chatter**: on/off delays and minimum on/off times, so contactors don't cycle.
- **Fail-safe**: no valid grid reading for 10 s → all AUTO outlets off. Board off → relays open.
- **Works offline**: the control loop needs neither WiFi nor MQTT.
- **WiFi setup from the phone**: on first boot the board opens its own `EMS-xxxx` network; the
  password is on the display and the setup page opens by itself.
- **Web page** with live values, outlet configuration, parameters, event log and a
  **simulation mode** to try everything on the bench without meters.
- **OLED display** with a boot animation tied to the real boot stages, rotating pages and live
  action views.
- **Home Assistant** (optional): over MQTT with discovery (ESP-IDF) or the native API (ESPHome),
  with a ready dashboard for the outlets and an Energy view ([tools/home_assistant](tools/home_assistant)).
- **Power outage history**: when the power went off and came back, on display, web page and
  Home Assistant.
- **Display on/off** from the web page or Home Assistant.

## How it decides

```
surplus = −P_grid                         (what is being exported right now)

every second:
  no valid grid reading for 10 s      → switch off every AUTO outlet
  import > 2900 W for 2 s             → cut the least important outlet that is on
  a measurement is running            → wait (it would spoil the measurement),
                                        unless the import does not come from that outlet:
                                        then stop measuring and switch it off
  the most important outlet that fits
     (surplus ≥ its power + 200 W)    → switch it on after 60 s
  it fits only without less important
     outlets                          → switch those off, wait 10 s, switch it on
  import > 100 W for 30 s             → switch off the least important AUTO outlet
```

Details, numbers and the bench tests are in [docs/en/CONTROL.md](docs/en/CONTROL.md).

## Hardware

| Part | Qty | Notes |
|---|---|---|
| Kincony KC868-A6 (ESP32, 6 relays, RS485, OLED) | 1 | the controller |
| Eastron SDM120M or DAC1100 V2 (Modbus) | 2 | grid (Modbus ID 1) and PV (ID 2) |
| Modular contactor 2P 25 A, 230 V coil | 1 per big load | the board's relays drive the coils |
| 12 V DIN power supply, 2 A breaker, twisted pair for RS485 | 1 | |

Full list with prices: [docs/en/BOM.md](docs/en/BOM.md) ([CSV](docs/BOM.csv)).
Single phase. Built for a 3 kW contract; the threshold is a parameter.

## Quick start

1. Install [ESP-IDF v6.1](https://docs.espressif.com/projects/esp-idf/), then build and flash:
   ```
   cd firmware
   idf.py build
   idf.py -p COM6 -b 230400 flash
   ```
2. Power the board: it opens the `EMS-xxxx` network. Connect the phone with the password shown on
   the display, pick your home network, and open the address the display shows.
3. Try it on the bench: enable a few outlets and the **Simulation** section, set PV and house power,
   watch the outlets being tried and measured.
4. Wire the meters and contactors ([docs/en/WIRING.md](docs/en/WIRING.md)), then follow
   [docs/en/INSTALLATION.md](docs/en/INSTALLATION.md).

For the ESPHome version, instead of steps 1 and 2: [docs/en/ESPHOME.md](docs/en/ESPHOME.md).

## Documentation

| | English | Italiano |
|---|---|---|
| Installation, first boot, checks | [INSTALLATION](docs/en/INSTALLATION.md) | [INSTALLAZIONE](docs/it/INSTALLAZIONE.md) |
| Wiring, pins, Modbus registers | [WIRING](docs/en/WIRING.md) | [CABLAGGIO](docs/it/CABLAGGIO.md) |
| Control logic | [CONTROL](docs/en/CONTROL.md) | [CONTROLLO](docs/it/CONTROLLO.md) |
| Web page, parameters, simulation | [USAGE](docs/en/USAGE.md) | [USO](docs/it/USO.md) |
| Field test checklist and logger | [FIELD_TEST](docs/en/FIELD_TEST.md) | [PROVA_SUL_CAMPO](docs/it/PROVA_SUL_CAMPO.md) |
| Display: animation and pages | [DISPLAY](docs/en/DISPLAY.md) | [DISPLAY](docs/it/DISPLAY.md) |
| Bill of materials | [BOM](docs/en/BOM.md) | [DISTINTA](docs/it/DISTINTA.md) |
| Firmware, build, MQTT, preview tools | [FIRMWARE](docs/en/FIRMWARE.md) | [FIRMWARE](docs/it/FIRMWARE.md) |
| ESPHome version with battery | [ESPHOME](docs/en/ESPHOME.md) | [ESPHOME](docs/it/ESPHOME.md) |
| To do | [TODO](docs/en/TODO.md) | [DA_FARE](docs/it/DA_FARE.md) |
| History | [CHANGELOG](docs/CHANGELOG.md) | |

The firmware can be built in **Italian** (default) or **English**: display, web pages, events and
Home Assistant names ([how](docs/en/FIRMWARE.md#language-italian-or-english)). The documentation
shows the Italian screens and translates every label; the comments in the source code are in Italian.

## Repository layout

```
firmware/            ESP-IDF firmware with MQTT (main/ = all the sources)
esphome/             ESPHome version with battery (see docs/en/ESPHOME.md)
docs/en, docs/it     documentation in English and Italian
docs/images          screenshots and OLED animations
tools/oled_preview   render the OLED screens on a PC (same C code as the firmware)
tools/field_log.py   log the board to CSV during the field test
tools/power_log_test tests of the outage history on a PC
tools/home_assistant ready-made Home Assistant dashboard for the outlets
```

## ⚠️ Safety

This project works on mains wiring. The line from the grid meter is upstream of the house main
switch and stays live when that switch is open. Have the panel work done by a qualified
electrician and follow your local rules. The software can fail: the water heater thermostats and
the breakers stay in place, the board only decides *whether* a load may run.
Use at your own risk.

## License

[GNU GPL v3.0](LICENSE): you may use, modify and share it, and versions you distribute
must stay open source under the same license.
