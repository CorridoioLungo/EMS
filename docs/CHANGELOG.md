# Changelog

Everything from December 2026 on was written by Claude (Anthropic) through Claude Code and tested
on the real board by the maintainer.

## December 2026

### Outlets and energy in Home Assistant
- All 6 outlets are published to Home Assistant, also unused ones, with new controls: *used*,
  *hidden* (for the dashboard only), *name* and *priority*. Entity IDs are fixed
  (`ems_load1_…`), so renaming an outlet does not break dashboards.
- Ready-made *Prese* dashboard (Italian and English, from `tools/home_assistant/gen_dashboard.py`):
  a card per outlet with state, power and Auto / Off / On buttons, hidden when *hidden* is on, and
  the settings of all outlets below. It is built into the firmware: the web page has *Copy
  dashboard* and *download* (`/ha/dashboard.yaml`), to paste in Home Assistant's raw editor.
- The general sensors used by the dashboard also get fixed entity IDs (`sensor.ems_kc868_a6_…`),
  the same in the Italian and English firmware.
- A missing meter now makes its powers *unknown* in Home Assistant instead of leaving the last
  value (the 3 kW of solar left over from a simulation kept showing in the Energy dashboard).

### DAC1100 V2 meter
- The DAC1100 V2 works in place of the SDM120M and is recognised by itself (frequency at `0x0030`
  instead of `0x0046`): energies are read from `0x0500`/`0x0502`. The web page shows the model of
  each meter and refuses the ID change on a DAC1100 (done from its own menu). Tested on the board:
  voltage, power with its sign, imported and exported energy matching the meter's display.

### Power outage history and display on/off
- Outage history (`power_log.c`, `ds1307.c`): start and end of the last 20 power outages, using
  the DS1307 clock of the board (coin cell optional) and the internet time. Shown on a BLACKOUT
  display page, in a web section (with *clear history*) and as Home Assistant sensors.
  The module was prepared separately in `extras/power_log`; on integration the coin cell is
  now considered working only after the clock kept time for 2 minutes alone, so that a reset
  or a flash does not stop the backup heartbeat in NVS.
- Display on/off from the web page and from Home Assistant (switch), saved in the board. During
  WiFi setup the display turns on anyway.

### Italian or English firmware
- The language is chosen at build time (`idf.py menuconfig` → *EMS*, or `sdkconfig.en`): display,
  web pages, events, errors, parameter names and Home Assistant entities. Every text sits next to
  its translation as `TR("italiano", "english")` in the source; only the chosen language is built in.
  The serial log stays in Italian.
- The display no longer recognises an outlet swap from the status text: the controller reports it.

### Home Assistant over MQTT
- The broker is set from the web page (card *MQTT / Home Assistant*) and saved in the board;
  `secrets.h` is only the initial value. The card shows the connection state and the last error.
- Home Assistant discovery for the whole board: measurements (energy sensors usable in the Energy
  dashboard), control state, last event, load shedding, meter problems, and for every outlet in
  use its mode (selectable), relay, state, measured power and a re-measure button. The control
  parameters are editable numbers. Outlets enabled, disabled or renamed update Home Assistant.
- Topic base is now `ems/ems_<last 6 hex digits of the MAC>` instead of a fixed id, so two boards
  do not clash.
- Control parameters (names, units, limits) now come from one table used by both the web page and
  MQTT.

### Measurement interrupted on external import
- While an outlet is being measured, import that does not come from that outlet (sun gone,
  another appliance) above `off_import_w` for `off_delay_s` now stops the measurement and switches
  the outlet off, instead of waiting up to 90 s. A big outlet probed with little surplus is not
  affected by its own consumption.
- WiFi setup: fixed the screen going back to "CONFIGURA IL WIFI" after "Collega" when the board
  was already on the home network; a long IP address now wraps on the "WIFI OK" screen.

### Public release
- Repository prepared for publication: README and documentation in English and Italian
  (`docs/en`, `docs/it`), screenshots and OLED animations in `docs/images`, OLED preview tools in
  `tools/oled_preview`, a description comment at the top of every source file.
- Removed duplicates and personal details (house layout, network names); third-party datasheets
  are no longer in the repository.
- lwIP sockets raised from 10 to 16, to leave headroom for the web server, the setup DNS and MQTT
  together.

### WiFi setup from the phone
- On first boot (or holding USER for 5 s, or after 3 min without the home network) the board opens
  its own `EMS-xxxx` network, shows name and password on the display and serves a setup page that
  opens by itself (captive DNS). The home network is saved in NVS; `secrets.h` becomes optional.
- WiFi timeout of the boot animation raised to 30 s (some routers take 20–25 s).

### Display
- Boot animation: the "EMS" battery fills one letter per real boot stage (measurements, WiFi, MQTT).
- Rotating pages (flows, outlets, one page per outlet, device) and live views of the controller's
  actions (switching on, measuring, switching off, cancelled, shedding, swap).
- Only the changed columns are sent over I2C, so the relays on the same 100 kHz bus are never
  delayed.

### Control
- Priority swap: if a more important outlet fits only by switching off less important ones, they
  are switched off and it comes on 10 s later. At the end of a probe with import, less important
  outlets are switched off first.
- Fixed: the baseline for measuring an outlet included loads switched off a few seconds earlier, so
  an outlet switched on right after another one went off was measured as "draws nothing".
- From 2 water heaters to 6 outlets with priority, name and mode each. The power of each load is
  no longer set by hand: the board tries the outlets, measures them, and retries those that draw
  nothing.
- Control logic: surplus, import, shedding at 2900 W, learned power; simulation mode; new web page
  with status, AUTO/OFF/ON, parameters and Modbus ID change.

### Measurement
- New measurement architecture: 2 × Eastron SDM120M (grid and PV) on RS485/Modbus RTU, replacing
  SCT-013 clamps + ZMPT101B + ADS1115, which could not tell import from export.

### Board bring-up
- Builds with ESP-IDF v6.1.1 and runs on the KC868-A6: I2C (IO4/IO15), relays via PCF8574, SSD1306
  OLED, WiFi with reconnection, web page. MQTT made optional (off without a broker).

## January 2026

- First project skeleton: BOM, schematic, ESP-IDF scaffold with an ADS1115 driver, MQTT stub, web
  page. Entirely replaced by the work above (the MQTT part was only a stub).
