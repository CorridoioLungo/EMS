"""Converte frames.bin in boot_anim.gif con aspetto da OLED (pixel ingranditi)."""
import sys
from PIL import Image, ImageDraw
S = 5                                  # ingrandimento
ON, OFF, BG = (0, 235, 255), (14, 18, 22), (5, 6, 8)
data = open("frames.bin", "rb").read()
frames = []
for i in range(0, len(data), 1025):
    fb, inv = data[i:i + 1024], data[i + 1024]
    im = Image.new("RGB", (128 * S + 2 * S, 64 * S + 2 * S), BG)
    d = ImageDraw.Draw(im)
    for y in range(64):
        for x in range(128):
            on = (fb[(y >> 3) * 128 + x] >> (y & 7)) & 1
            if inv: on ^= 1
            d.rectangle([S + x * S, S + y * S, S + x * S + S - 2, S + y * S + S - 2], fill=ON if on else OFF)
    frames.append(im)
frames[0].save("boot_anim.gif", save_all=True, append_images=frames[1:], duration=40, loop=0)
# provino con fotogrammi chiave
keys = [int(k) for k in sys.argv[1:]] or [5, 13, 22, 34, 52, 70, 72, 100, 123]
sheet = Image.new("RGB", (frames[0].width, frames[0].height * len(keys)), BG)
for j, k in enumerate(keys): sheet.paste(frames[k], (0, j * frames[0].height))
sheet.save("keyframes.png")
