# Bill of materials

[Italiano](../it/DISTINTA.md) · [CSV](../BOM.csv)

Prices are indicative (2026, Italy) and change a lot between shops.

| # | Part | Qty | Choice | Notes | Price |
|---|---|---|---|---|---|
| 1 | Controller | 1 | Kincony KC868-A6 | ESP32-WROOM-32 4 MB, 6 relays, RS485, OLED connector, 12 V supply | check the shop |
| 2 | OLED display | 1 | 0.96" SSD1306 128×64 I2C (address 0x3C) | often sold with the A6; an SH1106 works by setting `OLED_COL_OFFSET` to 2 | 3–8 € |
| 3 | Energy meter | 2 | **Eastron SDM120M** (SDM120-Modbus) | 1 DIN module, direct connection 0.25–5(45) A, Modbus RTU on RS485, separate import/export energy. One for the **grid** (Modbus ID 1), one for the **PV** (ID 2). The MID version is not needed (not a billing measurement) | 35–55 € each |
| 4 | Modular contactor | 1 per big load | 2P, 25 A AC-1, 230 V AC coil (e.g. ABB ESB25-20N-06, Finder 22.32.0.230.4340, Hager ESC225) | coil driven by the NO contact of an A6 relay | 20–40 € each |
| 5 | 12 V DIN power supply | 1 | Mean Well HDR-15-12 (12 V, 1.25 A) or equivalent | feeds the A6 inside the panel | 12–20 € |
| 6 | Breaker | 1 | 1P+N 2 A, C curve | protects the A6 supply and the voltage circuits of the SDM120M | 10–20 € |
| 7 | Breakers for the loads | 1 per load | 1P+N 10–16 A, C curve | usually already there: check | — |
| 8 | RS485 cable | a few m | shielded twisted pair (e.g. LiYCY 2×2×0.5, or Cat5/6) | A/B to both SDM120M and to the A6 | 1–2 €/m |
| 9 | Termination resistor | 1–2 | 120 Ω ¼ W | only for buses longer than a few metres | < 1 € |
| 10 | Sundries | — | ferrules, terminals, labels, optional surge protector | | 10–30 € |

**Indicative total** with two contactors, excluding the board: about 130–220 €.

## Why the Eastron SDM120M

- It measures **active power** and keeps imported and exported energy apart: exactly what is
  needed to know whether there is surplus and to stay below the meter limit.
- It has its own display in the panel, so the readings are visible even with the A6 off.
- It speaks Modbus RTU: two wires to the RS485 port of the A6, nothing to calibrate.

An earlier design measured with SCT-013 current clamps, a ZMPT101B voltage module and an ADS1115
ADC. It only gave apparent power and could not tell import from export, so it was dropped.

## Why contactors

The relays of the A6 are small PCB relays. A water heater of 1.5 kW or more switched many times a
day needs a modular contactor rated for it (AC-1, 25 A). The relay only drives the coil.
