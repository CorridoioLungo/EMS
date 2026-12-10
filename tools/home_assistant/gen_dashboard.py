#!/usr/bin/env python3
"""Generate the Home Assistant "Prese" dashboard (Italian and English) for the EMS firmware.

    python gen_dashboard.py

Writes prese_dashboard.yaml (Italian) and prese_dashboard.en.yaml (English) next to this file.
The firmware embeds them (firmware/main/CMakeLists.txt) and serves them on its web page, so
run this script again and rebuild the firmware after changing the layout.
Entity IDs are fixed by the firmware (default_entity_id in mqtt_manager.c).
"""
import json
import re
from pathlib import Path

TEXT = {
    "it": dict(title="Prese", system="Impianto", state="Stato", grid="Rete", pv="Fotovoltaico",
               house="Casa", event="Ultimo evento", relay="Relè", prio="priorità", power="Potenza",
               mode="Modalità attuale", auto="Auto", off="Spento", on="Acceso",
               remeasure="Rimisura la potenza", unused="Presa non usata: tocca per usarla",
               settings="Impostazioni prese", outlet="Presa", name="Nome", used="Usata",
               hidden="Nascondi nella plancia", priority="Priorità (1 = più importante)",
               header="Plancia \"Prese\" per Home Assistant (EMS KC868-A6).\n"
                      "Impostazioni -> Plance -> Aggiungi plancia -> Nuova plancia da zero; aprila,\n"
                      "matita -> menu a tre puntini -> Editor di configurazione grezza, incolla tutto e salva."),
    "en": dict(title="Outlets", system="System", state="State", grid="Grid", pv="PV", house="House",
               event="Last event", relay="Relay", prio="priority", power="Power", mode="Current mode",
               auto="Auto", off="Off", on="On", remeasure="Measure power again",
               unused="Outlet not used: tap to use it", settings="Outlet settings", outlet="Outlet",
               name="Name", used="Used", hidden="Hide in the dashboard",
               priority="Priority (1 = most important)",
               header="\"Outlets\" dashboard for Home Assistant (EMS KC868-A6).\n"
                      "Settings -> Dashboards -> Add dashboard -> New dashboard from scratch; open it,\n"
                      "pencil -> three-dot menu -> Raw configuration editor, paste everything and save."),
}


def dashboard(t):
    sensor = lambda x: "sensor.ems_kc868_a6_" + x
    used = lambda i, s="on": {"condition": "state", "entity": f"switch.ems_load{i}_used", "state": s}

    def mode_button(i, option, name, icon):
        return {"type": "button", "name": name, "icon": icon, "show_state": False,
                "tap_action": {"action": "perform-action", "perform_action": "select.select_option",
                               "target": {"entity_id": f"select.ems_load{i}_mode"},
                               "data": {"option": option}},
                "grid_options": {"columns": 4, "rows": 2}, "visibility": [used(i)]}

    def outlet(i):
        return {"type": "grid",
                "visibility": [{"condition": "state", "entity": f"switch.ems_load{i}_hidden", "state": "off"}],
                "cards": [
                    {"type": "markdown", "text_only": True,
                     "content": f"## {{{{ states('text.ems_load{i}_name') }}}}\n"
                                f"{t['relay']} {i} · {t['prio']} {{{{ states('number.ems_load{i}_priority') | int(0) }}}}"},
                    {"type": "tile", "entity": f"sensor.ems_load{i}_state", "name": t["state"],
                     "grid_options": {"columns": 6}},
                    {"type": "tile", "entity": f"sensor.ems_load{i}_power", "name": t["power"],
                     "grid_options": {"columns": 6}},
                    {"type": "tile", "entity": f"select.ems_load{i}_mode", "name": t["mode"],
                     "grid_options": {"columns": 12}, "visibility": [used(i)]},
                    mode_button(i, "AUTO", t["auto"], "mdi:solar-power-variant"),
                    mode_button(i, "OFF", t["off"], "mdi:power-off"),
                    mode_button(i, "ON", t["on"], "mdi:power"),
                    {"type": "tile", "entity": f"button.ems_load{i}_remeasure", "name": t["remeasure"],
                     "hide_state": True, "grid_options": {"columns": 12}, "visibility": [used(i)]},
                    {"type": "tile", "entity": f"switch.ems_load{i}_used", "name": t["unused"],
                     "hide_state": True, "tap_action": {"action": "toggle"},
                     "grid_options": {"columns": 12}, "visibility": [used(i, "off")]},
                ]}

    def settings(i):
        return {"type": "entities", "title": f"{t['outlet']} {i} ({t['relay'].lower()} {i})",
                "state_color": True, "show_header_toggle": False, "grid_options": {"columns": 12},
                "entities": [
                    {"entity": f"text.ems_load{i}_name", "name": t["name"]},
                    {"entity": f"switch.ems_load{i}_used", "name": t["used"]},
                    {"entity": f"switch.ems_load{i}_hidden", "name": t["hidden"]},
                    {"entity": f"number.ems_load{i}_priority", "name": t["priority"]},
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
    here = Path(__file__).parent
    for lang, name in (("it", "prese_dashboard.yaml"), ("en", "prese_dashboard.en.yaml")):
        t = TEXT[lang]
        header = "".join(f"# {line}\n" for line in t["header"].splitlines())
        (here / name).write_text(header + "\n".join(to_yaml(dashboard(t))) + "\n", encoding="utf-8", newline="\n")
        print("written", name)
