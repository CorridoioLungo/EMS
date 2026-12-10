#!/usr/bin/env python3
"""Copy the OLED drawing code of the ESP-IDF firmware into the ESPHome version.

    python tools/esphome_sync.py          # copy
    python tools/esphome_sync.py --check  # only check, exit 1 if a copy differs

The display of the ESPHome version (esphome/components/ems_oled) compiles the same files as
firmware/main (ui_pages, boot_anim, the pure part of power_log, lang.h), with EMS_DRAW_ONLY so
that only the drawing part is built. The copies must stay identical: esphome/ has to be
self-contained (e.g. for the ESPHome add-on of Home Assistant), so they cannot be referenced in
place. Change the files in firmware/main, then run this script.
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "firmware" / "main"
DST = ROOT / "esphome" / "components" / "ems_oled"
FILES = ["ui_pages.c", "ui_pages.h", "boot_anim.c", "boot_anim.h", "power_log.c", "power_log.h", "lang.h"]


def main():
    check = "--check" in sys.argv
    differ = []
    for name in FILES:
        src, dst = (SRC / name).read_bytes(), DST / name
        if dst.exists() and dst.read_bytes() == src:
            continue
        differ.append(name)
        if not check:
            dst.write_bytes(src)
            print("copied", name)
    if check and differ:
        print("different from firmware/main:", ", ".join(differ), "- run python tools/esphome_sync.py")
        return 1
    if not differ:
        print("all copies up to date")
    return 0


if __name__ == "__main__":
    sys.exit(main())
