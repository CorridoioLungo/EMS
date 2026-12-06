# Installation

[Italiano](../it/INSTALLAZIONE.md)

> ⚠️ Mains wiring is dangerous. The line coming from the grid (exchange) meter is upstream of the
> house main switch and stays live when that switch is open. Panel work is for a qualified
> electrician.

## What you need

See [BOM.md](BOM.md). In short: a Kincony KC868-A6, two Eastron SDM120M meters, one modular
contactor for each big load, a 12 V DIN power supply, a 2 A breaker for the auxiliary circuits and
some twisted pair for RS485.

## Order of work

1. Flash the firmware ([FIRMWARE.md](FIRMWARE.md)) and connect the board to WiFi (next section).
   Try it in simulation on the bench ([USAGE.md](USAGE.md)) before going near the panel.
2. Mount on the DIN rail: SDM120M GRID, SDM120M PV, contactors, 12 V power supply, 2 A breaker.
3. Wire the two SDM120M in series on the phase of their lines, as in [WIRING.md](WIRING.md)
   ("L in" towards the source).
4. Wire each contactor coil through the NO contact of one relay of the A6.
5. Wire the RS485 bus: A to A, B to B, daisy chain A6 → SDM GRID → SDM PV.
6. First power-up with **only one** SDM120M on the bus: give it Modbus ID 2 from the web page
   (section "Misuratori SDM120M", *Cambio ID Modbus* from 1 to 2). Then connect the other one,
   which keeps the factory ID 1.
7. Check the meters (below), then enable the outlets on the web page and let the board try them.

## First boot: connecting the board to WiFi

<img src="../images/oled_setup.png" width="640" alt="Setup screens on the OLED: waiting for the phone, phone connected, connected to the home network">

1. On first boot, if it knows no home network, the board opens its own network `EMS-xxxx`.
   The name and the password (8 digits, always the same for that board) are on the display.
2. Connect the phone to that network: the setup page opens by itself. If it does not, browse to
   `http://192.168.4.1/wifi`.
3. Pick your home network, type its password, tap **Collega** (*Connect*). Within 40 s the board
   connects; the display shows **WIFI OK** and the address, e.g. `http://192.168.1.57`.
4. Put the phone back on the home network and open that address: outlets, priorities and
   parameters are set from there. The `EMS-xxxx` network switches itself off after a minute.

<img src="../images/web_wifi_setup.png" width="340" alt="WiFi setup page">

The board network comes back:
- when you hold the **USER** button of the A6 for 5 s (to change network);
- when the home network has been unreachable for 3 minutes. While it is on, the board retries the
  home network every 2 minutes if no phone is connected, so after a power cut it recovers by
  itself once the router is back.

You can also change network from the web page: link **Rete WiFi** at the top right.
The outlet control always runs, during setup and without WiFi too.

`firmware/main/secrets.h` can still hold a network (useful during development): it is used only
until one has been saved from the `/wifi` page.

## Checking the meters

With the SDM120M there is nothing to calibrate: they are class 1 energy meters that give active
power, voltage, current and energy directly over Modbus.

1. **Both answer**: the web page shows *Rete (ID 1): OK · FV (ID 2): OK*. The values match the
   meters' own displays.
2. **Grid direction**: with the PV producing and little consumption, **Rete** must be negative
   (export, shown in green). If it is positive, set *Verso misuratore rete* (`grid_sign`) to −1 on
   the web page, or swap L in / L out.
3. **PV direction**: **Fotovoltaico** must be positive while producing. Otherwise set
   `pv_sign` to −1.
4. **Balance**: house consumption = grid + PV must be positive and plausible. Quick test: switch on a
   known load (say a 1.5 kW heater) and check that the house consumption rises by about 1.5 kW.
5. **Compare with the utility meters**: after a few days, the exported energy of the GRID meter
   and the produced energy of the PV meter should be close to the readings of the official meters
   (a few percent of difference is normal).

## Safety checklist

1. Isolate upstream before working on the exchange line (the house main switch is not enough).
2. Put back the sealable terminal covers of the SDM120M.
3. Keep power cables and the RS485 pair physically apart.
4. Check that with the A6 switched off the loads stay off (NO contacts open).
5. Keep the water heater thermostats in series with their elements: the board only decides
   *whether* a heater may run.

## Troubleshooting

| Symptom | What to check |
|---|---|
| An SDM120M does not answer | A/B (try swapping them), Modbus ID and speed (factory 2400 8N1), the two meters must not share an ID |
| Power with the wrong sign | meter wired with L in / L out swapped: fix the wiring or set `grid_sign` / `pv_sign` to −1 |
| The A6 does not boot after connecting something | nothing may hold IO12 high at power-up (strapping pin) |
| An outlet is always "non assorbe" (*draws nothing*) | the appliance is off or its thermostat is open; check the contactor coil wiring |
| The phone does not open the setup page | browse to `http://192.168.4.1/wifi`; some phones need "stay connected without internet" |
| The display says WiFi failed at boot | some routers take 20–25 s to accept a client: the animation waits 30 s, the board keeps trying after that |
