# To do

[Italiano](../it/DA_FARE.md)

What is left to finish the project, as of 10 December 2026. The field test will tell the rest: many
things will only show up on the real installation.

## Field test

- [ ] Follow [FIELD_TEST.md](FIELD_TEST.md): measurements first, then one outlet, then all of them.
- [ ] Wire the second DAC1100 (PV) and give it Modbus ID 2 from its menu.
- [ ] Check grid and PV signs, house consumption and load shedding above 2900 W.
- [ ] Display tweaks found during the test (OLED, web page, dashboard).

## ESP-IDF firmware (MQTT)

- [ ] Flash it again (the board runs ESPHome now) and test the latest changes:
  - new outlet entity IDs in Home Assistant (`…ems_kc868_a6_presa_N_…`), after removing the ESPHome
    device;
  - "MQTT" in the boot animation and on the Device page;
  - "off, ready in N min" state, *pronta tra* sensor and web page.
- [ ] Test the English build.
- [ ] Move to the new ESP-IDF I2C driver (it builds with the legacy driver warning).

## ESPHome version

- [ ] Test the English build on the board.
- [ ] Optional: power outage history (DS1307; the legacy I2C driver clashes with ESPHome's),
  simulation, Modbus ID change from the web page.
- [ ] Building from a path with spaces: today it has to be copied to a folder without spaces
  ([ESPHOME.md](ESPHOME.md)).

## Home Assistant

- [ ] *Prese* dashboard: check the grey On button with the hourglass during the minimum off time.
- [ ] Set up the Energy dashboard (grid, return, solar).

## Battery

- [ ] Pick and buy it (brand, protocol: Modbus, network, or Home Assistant integration only).
- [ ] Connect it: the ESPHome version reads SOC and power from two Home Assistant sensors today; if
  needed, direct Modbus reading and support in the ESP-IDF firmware too.
- [ ] Test the "battery first" logic (SOC threshold 95%, 5% hysteresis).
