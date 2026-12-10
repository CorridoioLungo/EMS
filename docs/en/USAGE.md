# Using the board: web page, parameters, simulation

[Italiano](../it/USO.md)

Open `http://<board-address>/` from any device on the home network. The address is on the
display (page *DISPOSITIVO*) and in your router's client list. The page refreshes by itself.
This guide uses the labels of the Italian firmware and translates them; the English firmware
([FIRMWARE.md](FIRMWARE.md#language-italian-or-english)) shows the English labels directly.

<img src="../images/web_ui_full.png" width="560" alt="Full web page in simulation">

## Sections

| Section | Meaning |
|---|---|
| **Rete / Fotovoltaico / Consumo casa** | grid power (green and *immissione* = export, red and *prelievo* = import), PV production, house consumption. *Stato* is the controller status, *uptime* the time since boot |
| **Prese** (*outlets*) | priority, name, state (*ACCESA* on, *spenta* off, *PROVA* being tried, *ACCESA (misura)* on and being measured, *non assorbe* draws nothing, *non usata* unused), measured power, mode buttons **AUTO / OFF / ON**, **Rimisura** (forget the power and measure again) |
| **Eventi** (*events*) | the last 12 controller decisions, newest first, with the time since boot |
| **Configura prese** | which outlets are used (*Usata*), names and priorities (1 = most important). **Salva prese** saves |
| **Simulazione** | bench testing without meters (below) |
| **Parametri** | the parameters in the table below. **Salva** saves, **Ripristina default** restores the defaults |
| **Display** | **Acceso / Spento** (*on / off*) turns the display on or off; the choice is saved. During WiFi setup the display turns on anyway, because it shows the password of the board's network |
| **Blackout** | power outages: start, end, duration, and the state of the clock (*pila OK*: coin cell OK, *senza pila*: without coin cell). **Cancella storico** clears it. Details in [FIRMWARE.md](FIRMWARE.md#power-outage-history) |
| **Misuratori SDM120M** | state of the two meters, voltage, energy counters, and *Cambio ID Modbus* to change a meter's ID |
| **Rete WiFi** (link at the top) | change the home network ([INSTALLATION.md](INSTALLATION.md)) |

## Parameters

Saved in NVS (they survive reboots and firmware updates). Their role is explained in
[CONTROL.md](CONTROL.md).

| Web label | Name | Default | Meaning |
|---|---|---|---|
| Margine accensione | `margin_w` | 200 W | surplus needed on top of the outlet's measured power to switch it on |
| Ritardo accensione | `on_delay_s` | 60 s | how long the surplus must last before switching on |
| Soglia prelievo spegnimento | `off_import_w` | 100 W | import above which an outlet is switched off |
| Ritardo spegnimento | `off_delay_s` | 30 s | how long the import must last before switching off |
| Minimo acceso | `min_on_s` | 300 s | minimum on time |
| Minimo spento | `min_off_s` | 300 s | minimum off time, also in ON mode: meanwhile the state reads "spenta, pronta tra N min" (*off, ready in N min*) |
| Distacco immediato oltre | `shed_w` | 2900 W | import above which an outlet is cut at once (3 kW meter) |
| Riprova presa che non assorbe dopo | `idle_retry_s` | 1800 s | wait before retrying an outlet that drew nothing |
| Surplus minimo per provare una presa nuova | `probe_min_w` | 200 W | minimum surplus to try an outlet never measured |
| Verso misuratore rete / FV | `grid_sign` / `pv_sign` | 1 | −1 reverses the direction of a meter |

Outlets by default: none used, names "Presa 1"…"Presa 6", priorities 1…6, mode AUTO, power to be
measured.

*Ripristina default* restores the parameters but keeps the outlets (names, priorities, measured
powers) and the simulation state. To erase everything: `idf.py -p COMx erase-flash`, then flash
again (the WiFi network will have to be set again too).

## Trying it on the bench (simulation)

All you need is the KC868-A6 on 12 V and connected to WiFi. **The relays really switch: don't
connect loads during these tests.**

1. *Configura prese*: tick the outlets to try, give them a name and a priority, **Salva prese**.
2. *Simulazione*: tick **attiva**, set PV (*FV*), house consumption without outlets (*Casa*) and the
   power each outlet draws when on (0 = empty outlet, *Non assorbe* = appliance off). **Applica**.
3. For quick tests shorten the times in *Parametri* (e.g. delays 10 s, minimums 20 s); press
   **Ripristina default** at the end.
4. Watch *Prese* and *Eventi* (and the display): each outlet is tried and measured in priority
   order, the swap, switching off on import, load shedding above 2900 W.
5. Turn simulation off: the powers measured in simulation are forgotten.

The screenshots in this repository were taken this way, with PV 2600 W, house 350 W and four
outlets (1200, 0, 450 and 250 W).

## Checks on the real installation

1. With the loads disconnected, the page shows both meters *OK*.
2. Power direction: with the PV producing and little consumption, *Rete* is negative (export) and
   *Fotovoltaico* positive. Otherwise set `grid_sign` / `pv_sign` to −1.
3. *Consumo casa* is plausible (grid + PV).
4. Connect the loads, enable the outlets and let the board try them: the measured powers must
   match the loads.
5. Check load shedding by switching on loads by hand beyond the meter limit.

## MQTT and Home Assistant

Optional. In the *MQTT / Home Assistant* card enter the broker address (e.g.
`mqtt://192.168.1.10`), user and password and press *Salva e collega*: the card shows whether the board is
connected, and the board appears in Home Assistant as a device with measurements, outlets
(mode, state, measured power, re-measure, used, hidden, name, priority) and parameters.

In the same card, **Copy dashboard** (or *download*) gets the ready-made *Outlets* dashboard: in
Home Assistant create a new dashboard from scratch, open the *Raw configuration editor*, paste and
save. It shows a card per outlet with state, power and Auto / Off / On buttons, and the settings of
all outlets below. Details in [FIRMWARE.md](FIRMWARE.md#mqtt-and-home-assistant-optional) and in
[tools/home_assistant](../../tools/home_assistant).
