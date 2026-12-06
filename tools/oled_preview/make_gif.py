"""frames.bin -> GIF con aspetto da OLED. Uso: make_gif.py out.gif [ms_per_frame] [fotogrammi_da_salvare_come_png...]"""
import sys
from PIL import Image, ImageDraw
S = 4
ON, OFF, BG = (0, 235, 255), (14, 18, 22), (5, 6, 8)
out = sys.argv[1]; ms = int(sys.argv[2]) if len(sys.argv) > 2 else 100
stills = [int(a) for a in sys.argv[3:]]
data = open("frames.bin", "rb").read()
frames = []
for i in range(0, len(data), 1024):
    fb = data[i:i + 1024]
    im = Image.new("RGB", (130 * S, 66 * S), BG); d = ImageDraw.Draw(im)
    for y in range(64):
        for x in range(128):
            on = (fb[(y >> 3) * 128 + x] >> (y & 7)) & 1
            d.rectangle([S + x * S, S + y * S, S + x * S + S - 2, S + y * S + S - 2], fill=ON if on else OFF)
    frames.append(im)
if out.endswith('.gif'):
    frames[0].save(out, save_all=True, append_images=frames[1:], duration=ms, loop=0, optimize=True)
for k in stills: frames[k].save(f"{out.rsplit('.',1)[0]}_{k}.png")
