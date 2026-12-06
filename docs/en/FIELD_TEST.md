# Field test

[Italiano](../it/PROVA_SUL_CAMPO.md)

What to do when the board moves from the bench to the real installation. Go step by step: first
the measurements, then one outlet, then all of them, logging everything so you can check it later.

> ⚠️ Panel work is for a qualified electrician (see [INSTALLATION.md](INSTALLATION.md)).

## Before going to the panel

- [ ] Firmware up to date, board on the home WiFi, address written down.
- [ ] Simulation **off**, default parameters (*Ripristina default*).
- [ ] No outlet **used** (no tick in *Configura prese*).
- [ ] The logger works from the PC (section below).

## Day 1 – measurements only, no outlets

1. Mount and wire the two SDM120M as in [WIRING.md](WIRING.md).
2. With only one meter on the bus: *Cambio ID Modbus* from 1 to 2 on the PV meter. Then connect
   the grid meter too.
3. Checks (on the web page):
   - [ ] *Rete (ID 1): OK · FV (ID 2): OK*, values equal to the meters' displays;
   - [ ] with sun and little consumption **Rete is negative** (export, green); otherwise
     `grid_sign` = −1;
   - [ ] **Fotovoltaico is positive** while producing; otherwise `pv_sign` = −1;
   - [ ] **Consumo casa** plausible; switching on a known load (kettle, hair dryer) raises it by
     its power.
4. Start the logger and leave it running for at least a full day.

## Days 2–3 – one outlet

1. Connect the most important load (e.g. the water heater) through its contactor.
2. Enable it in *Configura prese*, priority 1, mode AUTO.
3. Checks:
   - [ ] with surplus the board **tries** it and measures its power (event "assorbe … W"), which
     matches the load;
   - [ ] when the water is hot it shows "non assorbe" (draws nothing) and is retried after 30 min;
   - [ ] with a cloud or in the evening it goes off (event "prelievo …");
   - [ ] no contactor chatter: at least 5 min between two switch-ons.

## Days 4–7 – all outlets

Add the other outlets one at a time, with the priorities you want. Checks:

- [ ] switching on in priority order, one outlet at a time;
- [ ] **swap**: when an important outlet fits only by switching off less important ones;
- [ ] **load shedding**: switching on big loads by hand (oven, hair dryer, washing machine
  heating) beyond the limit, the board cuts within 2 s and the meter does **not** trip;
- [ ] **measurement interrupted**: if a cloud passes during a measurement, the outlet goes off
  without waiting for the end.

## At the end of the week

- [ ] Compare exported energy (GRID meter) and produced energy (PV meter) with the official
  meters: a few percent of difference is normal.
- [ ] Estimate how much energy went into the outlets instead of the grid (from the CSV: periods
  with outlets on and grid close to zero).
- [ ] Tune the parameters if needed:
  - switching on and off too often → raise *Margine accensione* or the delays;
  - still exporting a lot with outlets off → lower the margin;
  - long import before switching off → lower *Ritardo spegnimento*.
- [ ] Write down what does not add up and open an issue on GitHub.

## The logger

[`tools/field_log.py`](../../tools/field_log.py) reads the board every 5 s over the home network
and saves everything to CSV. It needs only Python, no extra libraries. The PC must stay on.

```powershell
python tools\field_log.py 192.168.1.57
```

- `field_log/ems_YYYY-MM-DD.csv`: one row every 5 s with grid, PV, house, voltage, energies,
  Modbus errors, controller status and, for each outlet, on/state/measured power.
- `field_log/events.csv`: controller events (switch-ons, measurements, switch-offs, shedding).
- Options: `-i 10` reads every 10 s, `-o folder` changes the folder. If the board does not answer
  the logger waits and retries; if the board restarts it says so.

The CSV files open in Excel or LibreOffice (comma separator). With Home Assistant the same data
will go into its history and the logger will no longer be needed.
