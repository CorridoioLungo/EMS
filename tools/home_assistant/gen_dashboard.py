#!/usr/bin/env python3
"""Generate the Home Assistant "Prese" dashboard (Italian and English) for the EMS firmware.

    python gen_dashboard.py

Writes prese_dashboard.yaml (Italian) and prese_dashboard.en.yaml (English) next to this file.
The ESP-IDF firmware embeds them (firmware/main/CMakeLists.txt) and serves them on its web page,
so run this script again and rebuild the firmware after changing the layout.

One dashboard for both firmwares: the entity IDs are the ones Home Assistant gives to the ESPHome
version (esphome/) built in Italian, i.e. device name + entity name ("EMS KC868-A6" + "Presa 1
modalità" -> select.ems_kc868_a6_presa_1_modalita), with the names read from esphome/lang/it.yaml.
The ESP-IDF firmware sets the same IDs over MQTT (default_entity_id in mqtt_manager.c), in both
languages. Only the ESPHome version built in English has other IDs (English names): for it the
script also writes prese_dashboard.esphome.en.yaml.

    python gen_dashboard.py --device garage_ems_kc868_a6 [--english-names]

Dashboard for other entity IDs of the ESPHome version: Home Assistant puts the area in them when
the device is assigned to an area while it is being added (sensor.garage_ems_kc868_a6_...),
and the device name if it was renamed first. --device is the part between the domain and the
entity name, as in one of your entity IDs. Writes prese_dashboard.custom.yaml / .custom.en.yaml
(not committed).
"""
import argparse
import json
import re
import unicodedata
from pathlib import Path

ESPHOME_DEVICE = "ems_kc868_a6"   # friendly_name "EMS KC868-A6" in esphome/ems-kc868-a6.yaml

TEXT = {
    "it": dict(title="Prese", system="Impianto", state="Stato", grid="Rete", pv="Fotovoltaico",
               house="Casa", event="Ultimo evento", relay="Relè", prio="priorità", power="Potenza",
               mode="Modalità attuale", auto="Auto", off="Spento", on="Acceso",
               remeasure="Rimisura la potenza", unused="Presa non usata: tocca per usarla",
               settings="Impostazioni prese", outlet="Presa", name="Nome", used="Usata",
               hidden="Nascondi nella plancia", priority="Priorità (1 = più importante)",
               header="Plancia \"Prese\" per Home Assistant (EMS KC868-A6).\n"
                      "Impostazioni -> Plance -> Aggiungi plancia -> Nuova plancia da zero; aprila,\n"
                      "matita -> menu a tre puntini -> Editor di configurazione grezza, incolla tutto e salva.",
               energy="Energia"),
    "en": dict(title="Outlets", system="System", state="State", grid="Grid", pv="PV", house="House",
               event="Last event", relay="Relay", prio="priority", power="Power", mode="Current mode",
               auto="Auto", off="Off", on="On", remeasure="Measure power again",
               unused="Outlet not used: tap to use it", settings="Outlet settings", outlet="Outlet",
               name="Name", used="Used", hidden="Hide in the dashboard",
               priority="Priority (1 = most important)",
               header="\"Outlets\" dashboard for Home Assistant (EMS KC868-A6).\n"
                      "Settings -> Dashboards -> Add dashboard -> New dashboard from scratch; open it,\n"
                      "pencil -> three-dot menu -> Raw configuration editor, paste everything and save.",
               energy="Energy",
               esphome="\nOnly for the ESPHome version built in English (lang/en.yaml): its entity IDs come from\n"
                       "the English names. Both firmwares in Italian, or the ESP-IDF one: prese_dashboard.en.yaml."),
}


def slug(text):
    """Like Home Assistant's slugify: no accents, lowercase, words joined by _."""
    text = unicodedata.normalize("NFKD", text).encode("ascii", "ignore").decode()
    return re.sub(r"[^a-z0-9]+", "_", text.lower()).strip("_")


def esphome_ids(lang, device=ESPHOME_DEVICE):
    """Entity IDs of the ESPHome version: device name + entity name (from esphome/lang/)."""
    path = Path(__file__).parents[2] / "esphome" / "lang" / f"{lang}.yaml"
    names = dict(re.findall(r'^\s+(t_\w+):\s*"(.*)"', path.read_text(encoding="utf-8"), re.M))
    general = {"stato": "t_status", "potenza_rete": "t_grid_power", "potenza_fv": "t_pv_power",
               "consumo_casa": "t_house_power", "ultimo_evento": "t_last_event"}
    eid = lambda domain, name: f"{domain}.{device}_{slug(name)}"
    return (lambda x: eid("sensor", names[general[x]]),
            lambda domain, i, suffix: eid(domain, f"{names['t_outlet']} {i} {names['t_' + suffix]}"))


def dashboard(t, ids):
    sensor, load = ids
    used = lambda i, s="on": {"condition": "state", "entity": load("switch", i, "used"), "state": s}

    def select_mode(i, option):
        return {"action": "perform-action", "perform_action": "select.select_option",
                "target": {"entity_id": load("select", i, "mode")}, "data": {"option": option}}

    def mode_button(i, option, name, icon, visibility=()):
        return {"type": "button", "name": name, "icon": icon, "show_state": False,
                "tap_action": select_mode(i, option),
                "grid_options": {"columns": 4, "rows": 2}, "visibility": [used(i), *visibility]}

    def on_buttons(i):
        # Minimo spento: invece di ON, un pulsante grigio con il tempo che manca (fa comunque ON)
        wait = load("sensor", i, "ready_in")
        return [mode_button(i, "ON", t["on"], "mdi:power",
                            [{"condition": "or", "conditions": [
                                {"condition": "numeric_state", "entity": wait, "below": 1},
                                {"condition": "state", "entity": wait, "state": ["unavailable", "unknown"]}]}]),
                {"type": "tile", "entity": wait, "name": t["on"], "icon": "mdi:timer-sand",
                 "color": "grey", "vertical": True, "tap_action": select_mode(i, "ON"),
                 "icon_tap_action": select_mode(i, "ON"), "grid_options": {"columns": 4, "rows": 2},
                 "visibility": [used(i), {"condition": "numeric_state", "entity": wait, "above": 0}]}]

    def outlet(i):
        return {"type": "grid",
                "visibility": [{"condition": "state", "entity": load("switch", i, "hidden"), "state": "off"}],
                "cards": [
                    {"type": "markdown", "text_only": True,
                     "content": f"## {{{{ states('{load('text', i, 'name')}') }}}}\n"
                                f"{t['relay']} {i} · {t['prio']} {{{{ states('{load('number', i, 'priority')}') | int(0) }}}}"},
                    {"type": "tile", "entity": load("sensor", i, "state"), "name": t["state"],
                     "grid_options": {"columns": 6}},
                    {"type": "tile", "entity": load("sensor", i, "power"), "name": t["power"],
                     "grid_options": {"columns": 6}},
                    {"type": "tile", "entity": load("select", i, "mode"), "name": t["mode"],
                     "grid_options": {"columns": 12}, "visibility": [used(i)]},
                    mode_button(i, "AUTO", t["auto"], "mdi:solar-power-variant"),
                    mode_button(i, "OFF", t["off"], "mdi:power-off"),
                    *on_buttons(i),
                    {"type": "tile", "entity": load("button", i, "remeasure"), "name": t["remeasure"],
                     "hide_state": True, "grid_options": {"columns": 12}, "visibility": [used(i)]},
                    {"type": "tile", "entity": load("switch", i, "used"), "name": t["unused"],
                     "hide_state": True, "tap_action": {"action": "toggle"},
                     "grid_options": {"columns": 12}, "visibility": [used(i, "off")]},
                ]}

    def settings(i):
        return {"type": "entities", "title": f"{t['outlet']} {i} ({t['relay'].lower()} {i})",
                "state_color": True, "show_header_toggle": False, "grid_options": {"columns": 12},
                "entities": [
                    {"entity": load("text", i, "name"), "name": t["name"]},
                    {"entity": load("switch", i, "used"), "name": t["used"]},
                    {"entity": load("switch", i, "hidden"), "name": t["hidden"]},
                    {"entity": load("number", i, "priority"), "name": t["priority"]},
                ]}

    return {"title": t["title"], "views": [{
        "title": t["title"], "path": "prese", "icon": "mdi:power-socket-eu", "type": "sections",
        "max_columns": 3, "sections": [
            {"type": "grid", "cards": [
                {"type": "heading", "heading": t["system"], "heading_style": "title"},
                {"type": "tile", "entity": sensor("stato"), "name": t["state"], "grid_options": {"columns": 12}},
                {"type": "tile", "entity": sensor("potenza_rete"), "name": t["grid"], "vertical": True,
                 "grid_options": {"columns": 4}},
                {"type": "tile", "entity": sensor("potenza_fv"), "name": t["pv"], "vertical": True,
                 "grid_options": {"columns": 4}},
                {"type": "tile", "entity": sensor("consumo_casa"), "name": t["house"], "vertical": True,
                 "grid_options": {"columns": 4}},
                {"type": "tile", "entity": sensor("ultimo_evento"), "name": t["event"],
                 "grid_options": {"columns": 12}},
            ]},
            *[outlet(i) for i in range(1, 7)],
            {"type": "grid", "column_span": 3, "cards": [
                {"type": "heading", "heading": t["settings"], "heading_style": "title"},
                *[settings(i) for i in range(1, 7)],
            ]},
        ]}, {
        # Cards of the Energy dashboard: they need it configured (see docs/*/ESPHOME.md, Energia)
        "title": t["energy"], "path": "energia", "icon": "mdi:lightning-bolt", "type": "sections",
        "max_columns": 2, "sections": [
            {"type": "grid", "column_span": 2, "cards": [
                {"type": "energy-date-selection", "grid_options": {"columns": "full"}},
            ]},
            {"type": "grid", "cards": [
                {"type": "energy-distribution", "link_dashboard": True, "grid_options": {"columns": "full"}},
                {"type": "energy-sources-table", "grid_options": {"columns": "full"}},
            ]},
            {"type": "grid", "cards": [
                {"type": "energy-usage-graph", "grid_options": {"columns": "full"}},
                {"type": "energy-solar-graph", "grid_options": {"columns": "full"}},
            ]},
        ]}]}


RESERVED = {"on", "off", "yes", "no", "true", "false", "null", "y", "n"}


def scalar(v):
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, int):
        return str(v)
    if re.fullmatch(r"[A-Za-z_][\w .()=·-]*", v) and v.lower() not in RESERVED and not v.endswith(" "):
        return v
    return json.dumps(v, ensure_ascii=False)


def to_yaml(v, indent=0):
    pad, out = " " * indent, []
    if isinstance(v, dict):
        for k, x in v.items():
            if isinstance(x, (dict, list)) and x:
                out.append(f"{pad}{k}:")
                out += to_yaml(x, indent + 2)
            else:
                out.append(f"{pad}{k}: {scalar(x)}")
    else:
        for x in v:
            sub = to_yaml(x, indent + 2) if isinstance(x, (dict, list)) else [pad + "  " + scalar(x)]
            out.append(f"{pad}- {sub[0].lstrip()}")
            out += sub[1:]
    return out


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description="Generate the Prese dashboard")
    ap.add_argument("--device", help="entity ID prefix, e.g. garage_ems_kc868_a6")
    ap.add_argument("--english-names", action="store_true", help="ESPHome version built in English")
    args = ap.parse_args()
    here = Path(__file__).parent
    if args.device:
        device = slug(args.device)
        ids_lang = "en" if args.english_names else "it"
        files = (("it", ids_lang, "prese_dashboard.custom.yaml"), ("en", ids_lang, "prese_dashboard.custom.en.yaml"))
    else:
        device = ESPHOME_DEVICE
        files = (("it", "it", "prese_dashboard.yaml"),
                 ("en", "it", "prese_dashboard.en.yaml"),
                 ("en", "en", "prese_dashboard.esphome.en.yaml"))
    for lang, ids_lang, name in files:
        t = TEXT[lang]
        ids = esphome_ids(ids_lang, device)
        extra = t["esphome"] if ids_lang == "en" and not args.device else ""
        header = "".join(f"# {line}\n" for line in (t["header"] + extra).splitlines())
        (here / name).write_text(header + "\n".join(to_yaml(dashboard(t, ids))) + "\n",
                                 encoding="utf-8", newline="\n")
        print("written", name)
