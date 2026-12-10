# home_assistant

Ready-made *Prese* (outlets) dashboard for Home Assistant, for the EMS firmware with MQTT on.
*Plancia "Prese" pronta per Home Assistant.*

- **Impianto / System**: control state, grid / PV / house power, last event.
- **One card per outlet** (name, relay, priority): state, measured power, current mode,
  **Auto / Off / On** buttons and *measure again*. While the outlet waits for its minimum off time
  the On button turns grey with an hourglass and the minutes left (sensor *pronta tra*); it still
  sets ON. An unused outlet shows only a
  "tap to use it" tile. An outlet with *hidden* on disappears from here.
- **Outlet settings**: for all 6 outlets, name, *used*, *hidden* and priority.
- **Energia / Energy** view: the cards of Home Assistant's Energy dashboard (distribution, sources,
  usage, solar). They need the Energy dashboard set up once (see below).

**One dashboard for both firmwares** (ESP-IDF with MQTT, and ESPHome in `esphome/`). The entity IDs
(`select.ems_kc868_a6_presa_1_modalita` … `…_presa_6_…`, `sensor.ems_kc868_a6_…`) are the ones Home
Assistant gives to the ESPHome version built in Italian; the ESP-IDF firmware sets the same ones
over MQTT, in Italian and in English. Only the ESPHome version built in English has other IDs: use
[`prese_dashboard.esphome.en.yaml`](prese_dashboard.esphome.en.yaml).

*Una plancia sola per i due firmware: gli ID sono quelli che Home Assistant dà alla versione
ESPHome in italiano, e il firmware ESP-IDF usa gli stessi via MQTT.*

If Home Assistant already had the board with other IDs (older ESP-IDF firmware: `ems_load1_…`; or
the other firmware with the same IDs, which then get `_2`), remove the old device (Settings →
Devices) before adding the new one.

**ESPHome and areas.** The ESPHome version cannot fix its entity IDs: Home Assistant builds them
when the device is added, and if you pick an area at that moment the area goes in the ID too
(`sensor.garage_ems_kc868_a6_stato`); the same if the device was renamed first. Either add the
device without an area and assign it afterwards (IDs do not change then), or generate the
dashboard for your IDs, with the part between the domain and the entity name of any of them:

```sh
python gen_dashboard.py --device garage_ems_kc868_a6     # add --english-names for lang/en.yaml
```

It writes `prese_dashboard.custom.yaml` and `.custom.en.yaml` (git-ignored). *La stanza scelta
mentre si aggiunge il dispositivo ESPHome finisce negli entity_id: aggiungilo senza stanza e
assegnala dopo, oppure genera la plancia con `--device`.* The ESP-IDF firmware is not affected: it
sets its IDs over MQTT.

## Energy dashboard / *Plancia Energia*

Home Assistant keeps this setting outside dashboards, so it is done once by hand: Settings →
Dashboards → **Energy** (*Energia*):

| Section | Entity |
|---|---|
| Electricity grid → *Grid consumption* | `sensor.ems_kc868_a6_energia_prelevata` |
| Electricity grid → *Return to grid* | `sensor.ems_kc868_a6_energia_immessa` |
| Solar panels → *Solar production* | `sensor.ems_kc868_a6_energia_prodotta` |
| Home battery storage (ESPHome, once there is one) | the energy in / out sensors of the battery's own integration |

*Impostazioni → Plance → Energia: rete = Energia prelevata / Energia immessa, pannelli solari =
Energia prodotta; batteria = i sensori di energia della sua integrazione.* With the ESPHome version
built in English the names are `…_energy_imported`, `…_energy_exported`, `…_energy_produced`.

## Install / *Installazione*

ESPHome version: copy the file from here ([`prese_dashboard.yaml`](prese_dashboard.yaml)) and
follow steps 1–3 below. *Versione ESPHome: copia il file da qui e segui i passi 1–3.*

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
ESP-IDF firmware: both YAML files are embedded in it (`firmware/main/CMakeLists.txt`) and the board
serves the one of its language at `/ha/dashboard.yaml`.
