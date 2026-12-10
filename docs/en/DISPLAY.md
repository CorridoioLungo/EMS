# The OLED display

[Italiano](../it/DISPLAY.md)

The KC868-A6 has a 128×64 SSD1306 OLED. The firmware draws on it a boot animation, rotating
pages, live action views and the WiFi setup screens. Every picture here was rendered on a PC by
the same C code that runs on the board ([tools/oled_preview](../../tools/oled_preview)), so what
you see is pixel for pixel what the display shows. The pictures show the Italian firmware and the tables translate the texts; the English firmware
shows the translations directly ([FIRMWARE.md](FIRMWARE.md#language-italian-or-english)).

## Boot animation

<img src="../images/oled_boot.gif" width="420" alt="Boot animation, everything OK">
<img src="../images/oled_boot_no_wifi.gif" width="420" alt="Boot animation with WiFi and MQTT failing">

The three letters of the battery are the three **real** boot stages:

| Letter | Stage | OK when | Failed when |
|---|---|---|---|
| **E** | measurements | first valid reading of the GRID meter, or simulation on | no reading within 10 s |
| **M** | WiFi | the board has an IP address | no IP within 30 s, or no home network configured |
| **S** | services / MQTT | client connected to the broker, or at once if MQTT is not configured | WiFi failed, or no connection within 10 s of getting the IP |

What you see:
1. The battery is drawn from the centre; the letters appear "off", as dots.
2. One cell at a time, E → M → S:
   - **waiting**: the liquid slowly rises to ~70% and sways, the stage name is written below
     (`WIFI...`);
   - **OK**: the cell fills up, the letter turns negative, the cell flashes (`WIFI OK`);
   - **failed**: the liquid drains, the letter blinks and stays off (`WIFI NO`).
3. End: if everything is OK, a double flash of the screen and `ENERGY MANAGER`; otherwise the list
   of what is missing (e.g. `NO WIFI MQTT`) stays for ~3 s.

About 7 s with a normal boot; with errors it depends on the timeouts. The animation runs in its
own task: the rest of the boot (and the outlet control) goes on meanwhile.

<img src="../images/oled_boot_keyframes.png" width="260" alt="Key frames of the animation">
<img src="../images/oled_boot_anim.gif" width="420" alt="The animation alone">

## Rotating pages

<img src="../images/oled_pages.gif" width="520" alt="Rotating pages">

The pages follow one another by themselves. At the bottom there is a dot for each page and a dash
on the current one.

| Page | Content | Time |
|---|---|---|
| **Flows** | PV, grid and house icons in circles, joined by lines. A dotted line is idle; a solid line with moving "packets" shows the direction of the flow. Under each icon the power, rounded to 100 W. The ring is doubled when the node is part of a flow. `SIM` at the top left when simulation is on. Export is shown with `+` (a gain), import with `-` (`UI_GRID_SHOW_GAIN` in `ui_pages.h`) | 8 s |
| **Prese** (*outlets*) | 6 rounded squares with their number. Filled = on (measured power below). Empty = off (`OFF`), or `NA` if it draws nothing. Blinking = `PROVA` (being measured). Dotted border = outlet not used | 5 s |
| **Presa n** | One page for each used outlet: name, learned power, ON/OFF/PROVA/NA badge, how long it has been on or off, priority and mode, last measured change (or "Riprovo tra…", *retry in…*, if it draws nothing; "Pronta tra…", *ready in…*, until the minimum off time has passed) | 4 s each |
| **BLACKOUT** | only if there is at least one outage: the last 4 ("07/12 01:04  2h10m": start and duration; "?? fino …" if the start is unknown) and the clock state at the bottom | 5 s |
| **Dispositivo** (*device*) | IP, WiFi network and signal, uptime, state of meters and MQTT, and at the bottom "Tutto OK" (*all OK*) or "Controlla: …" (*check: …*) | 5 s |

<img src="../images/oled_variants.png" width="520" alt="Flows with export, with import in the evening, at night; device page without WiFi">

## Live actions

<img src="../images/oled_actions.gif" width="520" alt="Live action views">

When the controller is about to do something, the rotation pauses and the view of that action
appears. When the action is over, the rotation resumes where it was.

| View | When | What it shows |
|---|---|---|
| **ACCENDO / PROVO UNA PRESA** (*switching on / trying an outlet*) | the surplus is enough for an outlet and the on delay is running | outlet box with a rotating dashed border, big countdown, current surplus, power needed (learned power + margin) or "Mai misurata" (*never measured*), progress bar |
| **SPENGO** (*switching off*) | import above threshold, off delay running | blinking box of the outlet that will go off, countdown, import and threshold, bar |
| **MISURO LA PRESA** (*measuring the outlet*) | an outlet is being measured | "Si assesta Ns" (*settling*) for 30 s, then "Campioni n/60" (*samples*), scrolling consumption chart, bar over the 90 s |
| **SCAMBIO PRESE** (*swapping outlets*) | priority swap in progress | the more important outlet about to come in, indeterminate bar |
| **DISTACCO!** (*load shedding*) | import over the limit | blinking header, warning triangle, import and limit |
| **ACCESA / SPENTA** (*on / off*) | an outlet has just changed state | confirmation for 3 s, the box opens from the centre |
| **… ANNULLATA/O** (*cancelled*) | the countdown disappears without switching | for 2 s: "il surplus non basta più" (*surplus no longer enough*) / "il prelievo è rientrato" (*import is back below threshold*) |

When several actions happen together, the order of importance is: shedding, confirmation,
measurement, swap, switching off, switching on.

<img src="../images/oled_actions.png" width="520" alt="One frame of each action view">

## WiFi setup

<img src="../images/oled_setup.png" width="640" alt="Setup screens">

While the board network is on, this view replaces the rotation (only load shedding is more
important):
1. **CONFIGURA IL WIFI**: board network name, its password and the address `192.168.4.1`;
2. **Telefono collegato** (*phone connected*): "choose the network from the phone";
3. **WIFI OK**: the home network and the address to open, e.g. `http://192.168.1.57`.

## I2C budget

The I2C bus runs at 100 kHz because of the relay PCF8574 on the same bus. A full screen costs about
95 ms, so `ssd1306_fb.c` sends only the columns that changed: during the boot animation the worst
frame takes ~31 ms and the average ~5 ms, during a page about 10 ms. The whole screen is redrawn
only when the page changes. The relays always get the bus in time.
