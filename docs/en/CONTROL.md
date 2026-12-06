# Control logic

[Italiano](../it/CONTROLLO.md)

Implemented in [`firmware/main/controller.c`](../../firmware/main/controller.c), run every second
on the KC868-A6. It does not depend on WiFi, MQTT or Home Assistant.

The board drives **6 outlets** (relays 1–6), each with a **priority**. You don't tell it what is
plugged in or how much it draws: the first time, it tries each enabled outlet, measures its real
power and from then on knows when it is worth switching it on. The nameplate power of the load is
never used.

## Quantities

- **P_grid**: SDM120M GRID meter. Positive = import, negative = export.
- **P_PV**: SDM120M PV meter (production).
- **P_house** = P_grid + P_PV.
- **Surplus** = −P_grid (how much is being exported).

Measuring the grid is enough: a load that is on is already part of P_grid, so there is no need for
one meter per outlet.

## Outlet settings (web page)

- **Usata** (*used*): unused outlets always stay off and are never tried.
- **Nome** (*name*): just to recognise it (max 19 characters).
- **Priorità** (*priority*): 1 = most important. With surplus the highest priority goes on first;
  with import or load shedding the lowest goes off first.
- **Modalità** (*mode*): AUTO (managed by the controller), OFF (always off), ON (always on, except
  for load shedding: after shedding it comes back after `min_off_s` and only when import is below
  `shed_w` − 300 W).
- **Rimisura** (*measure again*): forgets the measured power; the outlet will be tried again. Use it
  when you change what is plugged in.

## Rules, in order of precedence

1. **No measurement** (no valid grid reading for 10 s): every AUTO outlet is switched off.
2. **Load shedding** (meter limit): if P_grid stays above `shed_w` (default 2900 W) for 2 s, the
   lowest-priority outlet that is on is cut at once, ignoring the minimum on time. AUTO outlets
   first, then manual ON ones.
3. **Switching on with surplus**: the controller picks the AUTO outlet that is off and has the
   highest priority among those that "fit":
   - if its power is known: surplus ≥ power + `margin_w` (200 W);
   - if it has never been measured: surplus ≥ `probe_min_w` (200 W). This is a **probe**.

   If an important outlet does not fit, the next one that fits is used. The condition must last
   `on_delay_s` (60 s). An outlet is not switched on again before `min_off_s` (300 s).
4. **Priority swap**: if a measured outlet does not fit in the surplus, but would fit by switching
   off **less important** outlets that are on (AUTO, measured, on for at least `min_on_s`), the
   controller switches off the lowest-priority ones, as many as needed, waits 10 s and switches on
   the more important one. The swap too must be possible for `on_delay_s`. If after the 10 s the
   surplus is no longer enough, the swap is cancelled. The outlets switched off can come back later
   when they fit again.

   Example: house 200 W, outlet 3 (priority 3, 700 W) on, outlet 1 (priority 1, 1200 W) off.
   It needs 1200 + 200 W of margin = 1400 W. With PV at 1500 W there are 1300 W available: no
   swap. With PV at 1650 W there are 1450 W: outlet 3 goes off and outlet 1 goes on.
5. **Switching off on import**: if P_grid stays above `off_import_w` (100 W) for `off_delay_s`
   (30 s), the lowest-priority AUTO outlet is switched off, provided it has been on for at least
   `min_on_s` (300 s).

## Measuring an outlet

After each switch-on the controller waits 30 s, then takes 60 samples of P_house and computes
their **median**. It compares it with the median of the seconds before switching on (up to 30),
taken only after the last switching of *any* outlet: otherwise an outlet that was switched off a
moment earlier would spoil the comparison. If less than 5 s have passed since the last switching,
the outlet is switched on without measuring it. The median ignores the spikes of the fridge and
other loads.

- **Draws nothing** (*non assorbe*: increase below 30% of the known power, or below 50 W for an
  outlet never measured): empty outlet, appliance off or water heater already hot. The outlet is
  switched off and retried after `idle_retry_s` (30 min). The known power is kept.
- Otherwise the power is **learned**: the first measurement sets it, the following ones update it
  with a weighted average (70% old, 30% new). The value is saved in NVS.
- If it was a probe and at the end of the measurement the house is importing more than
  `off_import_w`: if switching off less important outlets (on for at least `min_on_s`) cancels the
  import, those go off; otherwise the probed outlet goes off at once. It now has a known power and
  will come back when it fits.
- While a measurement is running (about 90 s) no other outlet is switched on and the normal
  switching off for import waits, because it would spoil the measurement. Load shedding is always
  active.
- **Measurement interrupted**: if during the measurement the house imports for reasons that do not
  depend on the outlet being measured (the sun goes, something else is switched on), above
  `off_import_w` for `off_delay_s`, the measurement is dropped and that outlet is switched off. Its
  known power does not change. The import that does not depend on the outlet is:
  - for an outlet already measured: import minus its known power;
  - for a probe (power unknown): house consumption before switching on minus the PV now, i.e. the
    import there would be without the outlet. This needs the PV meter.

  So a big outlet probed with little surplus is not interrupted by its own consumption: the end of
  the probe decides (see above). Bench test: re-measuring a 1200 W heater, PV from 2000 to 0 W →
  switched off after 11 s; same with a probe; a 1200 W probe with 300 W of surplus and steady PV →
  not interrupted, measured 1202 W, then switched off for insufficient surplus.

## Simulation

From the web page you can turn on simulation: P_PV and P_house (without outlets) are set by hand,
and for each outlet you give the power it draws when on (0 = empty) and whether it "draws nothing".
It lets you test the logic on the bench without meters. The relays really switch.

When simulation is turned off, all measured powers are forgotten, because the simulated ones do
not apply to the real loads. *Ripristina default* (reset to defaults) does not leave simulation.

## Bench tests (December 2026, on the real board)

Times shortened to 10–20 s, in simulation: PV 3800 W, house 300 W, outlets 1–3 with 1500, 1100 and
600 W (priorities 1, 2, 3), outlet 4 enabled but empty.

- Outlets tried one at a time in priority order: measured 1497, 1091 and 606 W.
- Outlet 4: tried with 284 W of surplus, recognised as "draws nothing" (+5 W) and switched off, to
  be retried in 30 min.
- PV 3000 W: with import, the lowest-priority outlet (3) goes off.
- House 3500 W: outlet 2 shed in 2 s, then outlet 1 switched off for import.

Swap test: house 200 W, outlet 1 at 1200 W (priority 1), outlet 3 at 700 W (priority 3):

- PV 1500 W with outlet 3 on: no swap (1300 W available, 1400 W needed).
- PV 1650 W: outlet 3 goes off ("scambio per Presa 1", *swap for outlet 1*), 10 s later outlet 1
  goes on, measured 1212 W.
- The same test exposed a bug, now fixed: outlet 3, switched on 10 s after outlet 1 went off, was
  measured as "draws nothing (−496 W)" because the baseline still included outlet 1. Since then the
  baseline only uses samples taken after the last switching.
