"""Registratore per la prova sul campo / field-test logger.

Legge lo stato della scheda ogni N secondi e lo salva in un CSV (un file al giorno),
più un file con gli eventi del controllo. Solo libreria standard di Python.

Reads the board state every N seconds and saves it to a CSV (one file per day), plus a
file with the controller events. Python standard library only.

Uso / usage:
    python field_log.py 192.168.1.57            # ogni 5 s, nella cartella field_log/
    python field_log.py 192.168.1.57 -i 10 -o C:/misure
Ctrl+C per fermare / to stop. Se la scheda non risponde riprova da solo / retries by itself.
"""
import argparse
import csv
import json
import os
import sys
import time
import urllib.request
from datetime import datetime

LOADS = 6


def fetch(host):
    with urllib.request.urlopen(f"http://{host}/api/state", timeout=5) as r:
        return json.loads(r.read())


def header():
    h = ["time", "uptime_s", "grid_ok", "pv_ok", "grid_w", "pv_w", "house_w", "voltage_v",
         "grid_import_kwh", "grid_export_kwh", "pv_kwh", "modbus_errors", "sim", "status", "shedding"]
    for i in range(1, LOADS + 1):
        h += [f"l{i}_on", f"l{i}_state", f"l{i}_power_w"]
    return h


def load_state(x):
    if not x["enabled"]:
        return "unused"
    if x["probing"]:
        return "probe"
    if x["learn"]:
        return "measuring"
    if x["on"]:
        return "on"
    return "idle" if x["idle"] else "off"


def row(now, s):
    m, c = s["meter"], s["ctrl"]
    r = [now.isoformat(timespec="seconds"), s["uptime"], int(m["grid_ok"]), int(m["pv_ok"]),
         m["grid_w"], m["pv_w"], m["house_w"], m["v"], m["imp_kwh"], m["exp_kwh"], m["pv_kwh"],
         m["errors"], int(m["sim"]), c["status"], int(c["shedding"])]
    for x in c["loads"][:LOADS]:
        r += [int(x["on"]), load_state(x), x["power"] if x["learned"] else ""]
    return r


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("host", help="indirizzo della scheda / board address, es. 192.168.1.57")
    ap.add_argument("-i", "--interval", type=float, default=5, help="secondi tra due letture (5)")
    ap.add_argument("-o", "--out", default="field_log", help="cartella di uscita (field_log)")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")   # accenti nella console di Windows
    except AttributeError:
        pass

    seen = set()           # eventi già scritti: (uptime al momento dell'evento, testo)
    last_uptime = None
    print(f"Registro {a.host} ogni {a.interval:g} s in {os.path.abspath(a.out)} (Ctrl+C per fermare)")
    while True:
        t = time.time()
        now = datetime.now()
        try:
            s = fetch(a.host)
        except Exception as e:
            print(f"{now:%H:%M:%S} scheda non raggiungibile ({type(e).__name__}), riprovo")
            time.sleep(a.interval)
            continue

        if last_uptime is not None and s["uptime"] < last_uptime:
            seen.clear()   # la scheda si è riavviata: gli eventi ripartono da zero
            print(f"{now:%H:%M:%S} la scheda si è riavviata (uptime {s['uptime']} s)")
        last_uptime = s["uptime"]

        path = os.path.join(a.out, f"ems_{now:%Y-%m-%d}.csv")
        new = not os.path.exists(path)
        with open(path, "a", newline="", encoding="utf-8") as f:
            w = csv.writer(f)
            if new:
                w.writerow(header())
            w.writerow(row(now, s))

        with open(os.path.join(a.out, "events.csv"), "a", newline="", encoding="utf-8") as f:
            w = csv.writer(f)
            for e in reversed(s["ctrl"]["log"]):
                k = (e["t"], e["m"])
                if k in seen:
                    continue
                seen.add(k)
                w.writerow([now.isoformat(timespec="seconds"), e["t"], e["m"]])
                print(f"{now:%H:%M:%S} {e['m']}")

        time.sleep(max(0.0, a.interval - (time.time() - t)))


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
