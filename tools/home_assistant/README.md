# home_assistant

Ready-made *Prese* (outlets) dashboard for Home Assistant, for the EMS firmware with MQTT on.
*Plancia "Prese" pronta per Home Assistant.*

- **Impianto / System**: control state, grid / PV / house power, last event.
- **One card per outlet** (name, relay, priority): state, measured power, current mode,
  **Auto / Off / On** buttons and *measure again*. An unused outlet shows only a
  "tap to use it" tile. An outlet with *hidden* on disappears from here.
- **Outlet settings**: for all 6 outlets, name, *used*, *hidden* and priority.

The entity IDs used (`ems_load1_…` to `ems_load6_…`, `sensor.ems_kc868_a6_…`) are fixed by the
firmware, in Italian and in English, so the same dashboard works on any Home Assistant.

## Install / *Installazione*

The easiest way: on the board's web page, *MQTT / Home Assistant* card, press **Copy dashboard**
(or *download*). Then in Home Assistant:

1. Settings → Dashboards → *Add dashboard* → *New dashboard from scratch*, name it as you like.
2. Open it, pencil (edit) → three-dot menu → *Raw configuration editor*.
3. Replace everything with what you copied and save.

*Dalla pagina della scheda, riquadro MQTT / Home Assistant: **Copia plancia** (o scarica). In Home
Assistant: Impostazioni → Plance → Aggiungi plancia → Nuova plancia da zero; aprila, matita →
menu a tre puntini → Editor di configurazione grezza; incolla e salva.*

The same files are here: [`prese_dashboard.yaml`](prese_dashboard.yaml) (Italian) and
[`prese_dashboard.en.yaml`](prese_dashboard.en.yaml) (English).

## Changing the layout

Edit [`gen_dashboard.py`](gen_dashboard.py), run `python gen_dashboard.py` and rebuild the
firmware: both YAML files are embedded in it (`firmware/main/CMakeLists.txt`) and the board
serves the one of its language at `/ha/dashboard.yaml`.
