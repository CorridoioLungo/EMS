# Wiring

[Italiano](../it/CABLAGGIO.md)

> ⚠️ Live parts. The line from the exchange meter is upstream of the house main switch and stays
> live with that switch open. Work for a qualified electrician.

## Principle

The PV line joins the grid line in the panel, upstream of the house loads. One meter measures the
grid side **before** the junction, the other measures the PV line.

```
 Exchange (grid) meter ──► [SDM120M #1 "GRID", ID 1] ──┐
                            L in = grid side            │
                                                        ├──► house main switch ──► loads
 PV production meter ────► [SDM120M #2 "PV", ID 2] ────┘
                            L in = inverter side

 RS485:  KC868-A6 A ── SDM#1 A ── SDM#2 A
         KC868-A6 B ── SDM#1 B ── SDM#2 B        (twisted pair, daisy chain)

 Loads:  A6 relay 1 (NO) ──► coil of contactor K1 ──► load 1
         A6 relay 2 (NO) ──► coil of contactor K2 ──► load 2
         …                                            up to 6
```

## Eastron SDM120M meters

- **SDM #1 – GRID**: in series on the **phase** of the line from the exchange meter, **before**
  the point where the PV line joins. "L in" towards the grid, "L out" towards the house.
  Result: *imported energy* = taken from the grid, *exported energy* = fed into the grid.
- **SDM #2 – PV**: in series on the **phase** of the PV line, before the junction. "L in" towards
  the inverter: production shows up as *imported energy*.
- Neutral: each meter has its own N terminal for voltage measurement and supply.
- 45 A max, 5 A base, 0.25 A start (SDM120 datasheet).
- House consumption = P_grid + P_PV (computed by the firmware). One meter on the grid is enough to
  control the outlets; the PV meter is used for display and for the house consumption.

### Modbus settings (SDM120-Modbus RTU protocol)

- Factory default: **2400 baud, 8N1, ID 1**. Allowed speeds: 1200, 2400, 4800, 9600.
- The two meters need **different IDs**. The firmware expects GRID = 1 and PV = 2
  (`METER_ID_GRID` / `METER_ID_PV` in `firmware/main/config.h`). To change the ID, connect only
  that meter and use *Cambio ID Modbus* on the web page: it writes holding register `0x0014`
  (Meter ID, float, 1–247) with function 0x10. The change is immediate.
- Optional: 9600 baud for both (holding register `0x001C`, value 2; needs a meter restart and
  changing `RS485_BAUD` in `config.h`).

### Registers read by the firmware (function 0x04, float32 big-endian, 2 registers each)

| Quantity | Address | Unit |
|---|---|---|
| Voltage | 0x0000 | V |
| Current | 0x0006 | A |
| Active power | 0x000C | W |
| Frequency | 0x0046 | Hz |
| Imported active energy | 0x0048 | kWh |
| Exported active energy | 0x004A | kWh |

The protocol does not document the sign of the active power while exporting. Check it at the first
connection with the PV producing: if the GRID power stays positive while exporting, set
`grid_sign` to −1 on the web page (*Verso misuratore rete*). The same applies to the PV meter with
`pv_sign`. The firmware does not guess the direction by itself.

### Alternative: DAC1100 V2

The DAC1100 V2 (single-phase, 100 A, bidirectional) has been tested on the board and works in place
of the SDM120M. The firmware recognises it by itself (from the frequency at `0x0030`) and the web
page shows the model next to "OK".

- Terminals: L from the meter (**IN**) on **2**, L to the house (**OUT**) on **1**, N on 3/4/5;
  RS485 **8 = A**, **7 = B**, 6 = G (not needed).
- Same factory settings: 2400 baud, 8N1, ID 1. **The ID can only be changed from the meter's
  menu** (hold the button 5 s, password, `Id` item): the web page refuses the ID change.
- When exporting, the power is negative, as the firmware expects.
- Registers (function 0x04, float32): voltage, current and power as on the SDM120M; frequency
  `0x0030`; imported energy `0x0500`, exported `0x0502`, total `0x0504`.

The two models can be mixed: each meter is recognised on its own.

## KC868-A6

<img src="../images/oled_variants.png" width="520" alt="OLED pages: power flows by day, evening and night, device page">

| Function | Connection | GPIO / address |
|---|---|---|
| RS485 (MAX13487, automatic direction) | A/B terminals | TX = IO27, RX = IO14 (UART2) |
| Relays (PCF8574, active low) | relay terminals 1…6 | I2C 0x24 |
| Digital inputs (PCF8574) | DI terminals 1…6 | I2C 0x22 (not used) |
| OLED SSD1306 128×64 | display connector | I2C 0x3C |
| RTC DS1307 | on board | I2C 0x68, outage history (CR1220 coin cell optional) |
| I2C bus | — | SDA = IO4, SCL = IO15, 100 kHz |
| USER button | on board | IO0 (hold 5 s = WiFi setup) |
| Power | 12 V DC | from the DIN power supply |

**Do not use IO12** for anything that can hold it high at power-up: it is a strapping pin, and
high at boot selects 1.8 V flash, so the board does not start.

## Outlets and loads

- Each A6 relay (1–6) drives one outlet; name and priority are set from the web page.
- Big loads (water heaters, heat pumps…) go through a **modular contactor** 2P 25 A with a
  230 V AC coil. The coil is fed through the **NO** contact of the relay and protected by the 2 A
  breaker. Small loads (a few hundred watts) can use the relay contact directly, within its rating.
- A water heater keeps its mechanical thermostat in series with the element: the A6 only decides
  *whether* it may heat; when the water is hot the heater stops by itself and the board sees the
  outlet as "draws nothing".
- With the A6 off or faulty, the relays are open and the loads stay off. For a manual fallback, add a
  selector (AUTO / 0 / MAN) in parallel with the A6 contact.
