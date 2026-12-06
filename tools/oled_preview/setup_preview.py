"""Anteprima della schermata di configurazione WiFi (view_setup in ui_pages.c).

Ridisegna in Python la stessa impaginazione di view_setup(), usando il font 5x7
letto direttamente da firmware/main/ui_pages.c, e salva un PNG con tre stati:
in attesa del telefono, telefono collegato, collegata alla rete di casa.
Non serve nessuna libreria esterna (PNG scritto a mano con zlib).

Preview of the WiFi setup screen (view_setup in ui_pages.c). Re-draws the same
layout in Python with the 5x7 font read from ui_pages.c. No dependencies.

Uso / usage:  python setup_preview.py [out.png]
"""
import os
import re
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "..", "..", "firmware", "main", "ui_pages.c")
W, H = 128, 64
S = 4                                   # ingrandimento, come make_gif.py
ON, OFF, BG = (0, 235, 255), (14, 18, 22), (5, 6, 8)

# Dati di esempio (finti)
AP_SSID, AP_PASS, AP_IP = "EMS-1A2B", "48217703", "192.168.4.1"
HOME_SSID, HOME_IP = "CasaMia", "192.168.1.57"


def load_font():
    src = open(SRC, encoding="utf-8").read()
    body = src[src.index("font5x7[][5] = {"):]
    body = body[:body.index("};")]
    rows = re.findall(r"\{\s*(0x[0-9A-Fa-f]+(?:\s*,\s*0x[0-9A-Fa-f]+){4})\s*\}", body)
    return [[int(v, 16) for v in r.split(",")] for r in rows]


FONT = load_font()


class Screen:
    def __init__(self):
        self.px = [[0] * W for _ in range(H)]

    def fill_rect(self, x0, y0, x1, y1, on):
        for y in range(max(0, y0), min(H, y1 + 1)):
            for x in range(max(0, x0), min(W, x1 + 1)):
                self.px[y][x] = on

    def text(self, x, y, s, on=1):
        for ch in s:
            c = ord(ch)
            if c < 0x20 or c > 0x7E:
                c = ord("?")
            col = FONT[c - 0x20]
            for i in range(5):
                for j in range(7):
                    if col[i] & (1 << j) and 0 <= x + i < W and 0 <= y + j < H:
                        self.px[y + j][x + i] = on
            x += 6

    def header(self, title):
        self.fill_rect(0, 0, W - 1, 10, 1)
        self.text(2, 2, title, 0)


def view_setup(state, clients=0):
    """Stessa impaginazione di view_setup() in ui_pages.c."""
    s = Screen()
    if state == 3:
        s.header("WIFI OK")
        s.text(2, 14, ("Rete %s" % HOME_SSID)[:21])
        s.text(2, 28, "Configura da:")
        url = "http://%s" % HOME_IP
        if len(url) <= 21:                  # una riga = 21 caratteri
            s.text(2, 38, url)
        else:
            s.text(2, 38, "http://")
            s.text(2, 48, HOME_IP)
        return s
    s.header("CONFIGURA IL WIFI")
    if clients > 0:
        s.text(2, 14, "Telefono collegato")
        s.text(2, 26, "Scegli la rete")
        s.text(2, 35, "dal telefono")
        s.text(2, 48, "(%s/wifi)" % AP_IP)
        return s
    s.text(2, 13, "Collegati alla rete")
    s.text(2, 22, AP_SSID)
    s.text(2, 32, "Password %s" % AP_PASS)
    s.text(2, 45, "Poi %s" % AP_IP)
    return s


def write_png(path, screens, gap=4):
    sw, sh = (W + 2) * S, (H + 2) * S
    width = len(screens) * sw + (len(screens) - 1) * gap * S
    img = [[BG] * width for _ in range(sh)]
    for k, scr in enumerate(screens):
        ox = k * (sw + gap * S)
        for y in range(H):
            for x in range(W):
                c = ON if scr.px[y][x] else OFF
                for dy in range(S - 1):
                    row = img[S + y * S + dy]
                    for dx in range(S - 1):
                        row[ox + S + x * S + dx] = c
    raw = b"".join(b"\x00" + bytes(v for p in row for v in p) for row in img)

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, sh, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    open(path, "wb").write(png)


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "oled_setup.png"
    write_png(out, [view_setup(1), view_setup(1, clients=1), view_setup(3)])
    print("salvato", out)
