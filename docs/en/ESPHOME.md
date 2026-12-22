# ESPHome version

[Italiano](../it/ESPHOME.md)

[`esphome/`](../../esphome) holds a second firmware, built with [ESPHome](https://esphome.io),
**next to** the ESP-IDF one in [`firmware/`](../../firmware), which stays the main version. Only
one runs on the board at a time: you switch by flashing over USB.

It does what the ESP-IDF controller does, plus:

- it connects to Home Assistant through ESPHome's **native API** (no MQTT broker);
- it handles a **battery** (optional) that is charged before the outlets;
- it updates over WiFi (OTA) from the ESPHome dashboard in Home Assistant.

## What is in it

| File | Content |
|---|---|
| `ems-kc868-a6.yaml` | KC868-A6 configuration: WiFi, API, I2C, RS485, entities, parameters, display |
| `load.yaml` | one outlet (relay on the PCF8574 and its entities), included 6 times |
| `lang/it.yaml`, `lang/en.yaml` | entity names; pick the language in the `packages:` block |
| `components/ems/` | external C++ component: meter reading and outlet logic |
| `components/ems_oled/` | OLED: boot animation and pages, with the same code as the ESP-IDF firmware |
| `secrets.example.yaml` | template for `secrets.yaml` (credentials, never published) |

The `ems` component is a port of `meter.c` and `controller.c`:

- **meters**: Modbus RTU over RS485 (UART2, GPIO27/14, 2400 8N1), ID 1 grid and ID 2 PV, one request
  at a time without blocking anything else. The model is recognised as in the ESP-IDF firmware:
  a plausible frequency at `0x0046` → SDM120M, at `0x0030` → DAC1100 V2; energies are read from
  `0x0048` (SDM120M) or `0x0500` (DAC1100). A meter that stops answering is recognised again when
  it comes back;
- **outlets**: the same logic as [CONTROL.md](CONTROL.md), with the same times and thresholds:
  priorities, switch-on and switch-off delays, minimum times, shedding above the meter limit,
  automatic power measurement of each outlet, swap with less important outlets, "not drawing" with
  a later retry, measurement stopped by external import.

## The display

The `ems_oled` component draws with **the same code** as the ESP-IDF firmware: `ui_pages.c`,
`boot_anim.c` and the formatting part of `power_log.c` are identical copies of the ones in
`firmware/main`, built with `EMS_DRAW_ONLY` (drawing only, without the FreeRTOS part). So boot
animation, rotating pages, action views and icons are pixel for pixel those of
[DISPLAY.md](DISPLAY.md). As in the ESP-IDF firmware only the changed columns are sent to the
display, in chunks of at most 12 ms so that nothing else is slowed down.

Differences are only in the data:

- the third letter of the animation and the *Device* page show **HA** (Home Assistant connected to
  the API) instead of MQTT; Home Assistant gets 20 s to connect instead of 10;
- the *BLACKOUT* page never shows: there is no outage history in this version;
- during WiFi setup (fallback network on and no connection) the page with name and password of the
  `EMS-KC868-A6` network shows.

After changing the drawing in `firmware/main`, copy it again with `python tools/esphome_sync.py`
(`--check` only checks); the ESPHome build warns when the copies differ.

## The battery

The battery is not chosen yet, so support is generic: the component reads two Home Assistant
sensors, set at the top of `ems-kc868-a6.yaml`:

```yaml
substitutions:
  battery_soc_entity: sensor.batteria_soc         # state of charge, %
  battery_power_entity: sensor.batteria_potenza   # W, > 0 charging, < 0 discharging
```

If the battery integration uses the opposite sign, use a template sensor in Home Assistant (or
`filters: - multiply: -1` on the `battery_power` sensor in the YAML). If the entities do not exist
the battery is ignored and everything works as without one.

Rule: **the battery is charged first**.

- Below `Battery SOC to give surplus to outlets` (default 95%) the power charging the battery does
  **not** count as surplus: outlets only get what goes to the grid anyway (battery already at its
  maximum charge power). With a zero-export hybrid inverter this usually means no outlet until the
  battery is full. The state is `Charging battery`.
- From the threshold up, charging counts as surplus: outlets switch on and the battery takes what
  is left. "Battery first" comes back when the SOC drops below threshold minus `Battery SOC
  hysteresis` (default 5%). The binary sensor `Battery full, surplus to outlets` shows the phase.
- **Discharging** always counts as import: outlets never drain the battery; if the battery starts
  discharging to keep them on, they are switched off as for grid import.
- **Shedding** only looks at real grid import (the limit is the meter's).
- House load, used to measure the outlets, becomes `grid + PV − battery`: if the inverter covers an
  outlet that just switched on by charging less, the measurement stays right.

The PV meter is assumed to measure only the solar output and the grid meter the exchange with the
utility meter. Once the battery is chosen, if it speaks Modbus it can be read directly from the
board (same bus, or ESPHome's `modbus_controller`) instead of the Home Assistant sensors.

## Build and flash

You need ESPHome (tested with 2026.11.2): either the **ESPHome Device Builder** add-on of Home
Assistant, or on the PC:

```powershell
python -m venv .venv-esphome
.venv-esphome\Scripts\pip install esphome
```

1. In `esphome/` copy `secrets.example.yaml` to `secrets.yaml` and fill in WiFi network, passwords
   and a new API key (the command to generate it is in the file). `secrets.yaml` is git-ignored.
2. Pick the language (`lang/it.yaml` or `lang/en.yaml`) and the battery entities.
3. The first time over USB (replaces the ESP-IDF firmware):

   ```powershell
   cd esphome
   ..\.venv-esphome\Scripts\esphome run ems-kc868-a6.yaml --device COM7
   ```

   Later, `esphome run ems-kc868-a6.yaml` and choose the over-the-air update.
4. Home Assistant finds the `EMS KC868-A6` device (Settings → Devices → ESPHome): confirm it and
   enter the API key.

On Windows the build stops at link time (`ldgen.py: error: unrecognized arguments`) if the folder
path contains spaces (e.g. `diy project`): an ESP-IDF limitation. Copy `esphome/` to a folder
without spaces (e.g. `C:\ems-esphome`) and build from there.

With the add-on: copy the `esphome/` folder to `/config/esphome/ems/` and add `ems-kc868-a6.yaml`;
paths (`components`, `load.yaml`, `lang/`) are relative to the file.

Back to the ESP-IDF firmware: `idf.py -p COM7 -b 230400 flash` from `firmware/`
([FIRMWARE.md](FIRMWARE.md)).

## First boot

- Without WiFi the board opens the `EMS-KC868-A6` network (password `ap_password` from
  `secrets.yaml`) with a page to pick the home network.
- All outlets start **unused**: turn on `Outlet n used` for those with something plugged in, as in
  the ESP-IDF firmware. Powers measured by the ESP-IDF firmware are not carried over: outlets are
  tested again.
- If powers have the wrong sign use `Invert grid meter direction` / `PV` (the ESP-IDF
  `grid_sign` / `pv_sign`).

## Home Assistant

Main entities (English names with `lang/en.yaml`):

| Entity | What |
|---|---|
| Grid power, PV power, House load | W; grid > 0 import, < 0 export |
| Surplus for outlets | the surplus used by the logic, battery included |
| Energy imported / exported / produced | kWh, usable in the Energy dashboard |
| Grid voltage, Grid/PV current, Frequency | measurements; voltage once a minute, at once if it changes by 3 V or more |
| State, Last event | as on the web page of the ESP-IDF firmware |
| Load shedding, Meter problem | binary sensors |
| Grid/PV meter model, Modbus errors | diagnostics |
| Outlet n mode / used / priority / name | controls (AUTO, OFF, ON) and configuration |
| Outlet n on / state / power, Outlet n re-measure | outlet state and "forget the power" |
| control parameters, battery thresholds | editable numbers, saved on the board |
| Display | turns the OLED on or off |

The board also serves a web page (ESPHome `web_server`) with all entities.

**"Prese" dashboard**: the same as for the ESP-IDF firmware,
[`tools/home_assistant/prese_dashboard.yaml`](../../tools/home_assistant/prese_dashboard.yaml)
(or `.en.yaml` for English texts). Entity IDs are the ones Home Assistant gives to this version
built in Italian (`select.ems_kc868_a6_presa_1_modalita`…), and the ESP-IDF firmware uses the same
over MQTT; only the ESPHome version built in English has other IDs and uses
`prese_dashboard.esphome.en.yaml`. When switching firmware, first remove the other firmware's
device in Home Assistant, or the new IDs end with `_2`. ESPHome cannot fix its own IDs: if you
pick an area while adding the device, Home Assistant puts it in the IDs
(`sensor.garage_ems_kc868_a6_stato`), and the same for a device renamed first. Add it without
an area and assign it afterwards, or generate the dashboard for your IDs:
`python tools/home_assistant/gen_dashboard.py --device garage_ems_kc868_a6` (writes
`prese_dashboard.custom.yaml`). The dashboard also has an *Energy* view
with the cards of Home Assistant's Energy dashboard.

**Energy dashboard**: Home Assistant only sets it up from its settings (Settings → Dashboards →
Energy): electricity grid = `Energia prelevata` (consumption) and `Energia immessa` (returned to the
grid), solar panels = `Energia prodotta` (`Energy imported` / `exported` / `produced` in English).
Once there is a battery, *Home battery storage* takes its energy in / out sensors (kWh) from its
own integration.

## Differences from the ESP-IDF firmware

- Home Assistant through the native API instead of MQTT (same entity IDs for the outlets and the
  dashboard sensors).
- No simulation, no power outage history (DS1307), no own web page with the meter ID change, no
  EMS page to pick the WiFi network from the phone (ESPHome's own is there).
- Battery and "Surplus for outlets" exist only here.
- Event texts follow the chosen language; the serial log is in Italian.
