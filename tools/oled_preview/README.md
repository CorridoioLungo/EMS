# OLED previews on a PC / Anteprime dell'OLED sul PC

These small programs compile the **same drawing code** that runs on the board
(`firmware/main/boot_anim.c`, `firmware/main/ui_pages.c`) for a PC, save the frames to
`frames.bin`, and the Python scripts turn them into GIFs and PNGs with an OLED look. All the
pictures in `docs/images/oled_*` were made this way.

*Questi programmi compilano per il PC lo **stesso codice di disegno** che gira sulla scheda, salvano
i fotogrammi in `frames.bin` e gli script Python li trasformano in GIF e PNG con l'aspetto di un
OLED. Tutte le immagini `docs/images/oled_*` sono fatte così.*

Requirements / requisiti: a C compiler (gcc, clang, or `python -m ziglang cc` after
`pip install ziglang`) and Python with Pillow (`pip install pillow`).
Run from this folder / dalla cartella `tools/oled_preview`:

```sh
# Boot animation / animazione di accensione
gcc -O2 -o boot_preview boot_preview.c ../../firmware/main/boot_anim.c
./boot_preview 500 3000 4000        # ms for measurements, WiFi, MQTT (negative = fails then)
python make_boot_gif.py             # -> boot_anim.gif, keyframes.png

# Rotating pages / pagine a rotazione
gcc -O2 -o pages_preview pages_preview.c ../../firmware/main/ui_pages.c ../../firmware/main/power_log.c -lm
./pages_preview 0 39                # scenario 0 sun, 1 evening, 2 night, 3 no WiFi; seconds
python make_gif.py oled_pages.gif 100

# Action views / viste delle azioni
gcc -O2 -o actions_preview actions_preview.c ../../firmware/main/ui_pages.c ../../firmware/main/power_log.c -lm
./actions_preview
python make_gif.py oled_actions.gif 100

# WiFi setup screens (pure Python, no compiler) / schermate di configurazione WiFi
python setup_preview.py oled_setup.png
```

`make_gif.py out.gif 100 12 40` also saves frames 12 and 40 as PNG.
English screens / schermate in inglese: add `-DCONFIG_EMS_LANG_EN=1` to the `gcc` lines
(`setup_preview.py` draws the WiFi setup screens in Italian only).
The data shown (loads, IP addresses, network names) are made up.
