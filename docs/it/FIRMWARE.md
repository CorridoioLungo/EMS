# Firmware

[English](../en/FIRMWARE.md)

Progetto ESP-IDF in [`firmware/`](../../firmware). C puro, niente Arduino, nessun componente esterno
oltre a ESP-IDF. I commenti nei sorgenti sono in italiano; ogni file inizia con una breve
descrizione di cosa fa.

## Compilare e caricare

Servono [ESP-IDF v6.1](https://docs.espressif.com/projects/esp-idf/) (provato con v6.1.1, GCC 15)
e un cavo USB **dati**. Su Windows, da PowerShell nella cartella `firmware/`:

```powershell
. C:\esp\esp-idf\export.ps1
idf.py build
idf.py -p COM6 -b 230400 flash
idf.py -p COM6 monitor        # log seriale, Ctrl+] per uscire
```

Su Linux/macOS: `. ~/esp/esp-idf/export.sh`, poi gli stessi comandi con `/dev/ttyUSB0`.

- Il convertitore USB della KC868-A6 (CH340) perde dati a 460800 baud: usare 230400.
- Dopo un aggiornamento ricaricare la pagina web con Ctrl+F5.
- Cancellare impostazioni, potenze misurate e rete WiFi: `idf.py -p COM6 erase-flash`, poi
  ricaricare il firmware.

### `secrets.h` (facoltativo)

La rete WiFi di casa si imposta dal telefono ([INSTALLAZIONE.md](INSTALLAZIONE.md)). Per
precaricare una rete, o per usare MQTT, copia `main/secrets.example.h` in `main/secrets.h`
(ignorato da git) e compilalo. La rete scritta lì viene usata solo finché non ne è stata salvata
una dalla pagina `/wifi`. Senza il file la compilazione stampa un avviso e usa valori segnaposto.

### Impostazioni di compilazione

`sdkconfig.defaults`: flash da 4 MB, una sola partizione applicazione grande e 16 socket lwIP (il
server web, il DNS della configurazione WiFi e MQTT ne usano più dei 10 di default).

## Moduli (`firmware/main/`)

| File | Cosa fa |
|---|---|
| `main.c` | ordine di avvio: impostazioni, relè, display + animazione, misure, controllo, WiFi, MQTT, server web, pagine; poi pubblica i valori MQTT ogni 5 s |
| `config.h` | pin, indirizzi I2C, numero di relè, ID Modbus |
| `settings.c` | parametri e configurazione delle prese in NVS |
| `modbus_rtu.c` | master Modbus RTU minimale sulla RS485 (UART2, IO27/IO14) |
| `meter.c` | lettura dei due SDM120M, oppure simulazione |
| `controller.c` | controllo delle prese: priorità, prova e misura, scambio, distacco ([CONTROLLO.md](CONTROLLO.md)) |
| `relay.c` | relè tramite il PCF8574 (I2C 0x24) |
| `ssd1306.c` | driver OLED di base (inizializzazione, testo) |
| `ssd1306_fb.c` | invio del framebuffer, solo le colonne cambiate |
| `boot_anim.c`, `boot_stages.c` | animazione di accensione legata alle fasi reali dell'avvio ([DISPLAY.md](DISPLAY.md)) |
| `ui_pages.c` | pagine a rotazione, viste delle azioni e schermata di configurazione |
| `wifi.c` | rete di casa in NVS, rete della scheda `EMS-xxxx` per la configurazione, DNS per la pagina che si apre da sola, tasto USER |
| `webserver.c` | pagine web e API JSON |
| `mqtt_manager.c` | client MQTT, attivo solo se `MQTT_BROKER_URI` non è vuoto |

La parte di disegno di `boot_anim.c` e `ui_pages.c` è C puro senza dipendenze da ESP-IDF (le parti
FreeRTOS sono sotto `#ifdef ESP_PLATFORM`): per questo le anteprime qui sotto girano sul PC.

## API HTTP

Tutto sulla porta 80, senza autenticazione: tieni la scheda su una rete fidata.

| Metodo | Percorso | Uso |
|---|---|---|
| GET | `/` | pagina principale |
| GET | `/api/state` | tutto in JSON: misure, controllo, prese, eventi, parametri, simulazione |
| POST | `/api/load` | modalità di una presa (`id`, `mode` = 0 AUTO / 1 OFF / 2 ON) |
| POST | `/api/load/forget` | dimentica la potenza misurata di una presa (`id`) |
| POST | `/api/loads` | configurazione prese (`e1..e6` usata, `n1..n6` nomi, `p1..p6` priorità) |
| POST | `/api/settings` | parametri (stessi nomi di [USO.md](USO.md)) |
| POST | `/api/settings/reset` | parametri ai valori di default |
| POST | `/api/sim` | simulazione (`enabled`, `pv`, `house`, `w1..w6` potenza delle prese, `i1..i6` non assorbe) |
| POST | `/api/meter_id` | cambia l'ID Modbus di un misuratore (`from`, `to`) |
| GET | `/wifi` | pagina di configurazione WiFi |
| GET | `/api/wifi/status` | stato del WiFi e della configurazione |
| GET | `/api/wifi/scan` | reti visibili |
| POST | `/api/wifi` | salva la rete di casa (`ssid`, `pass`) e si collega |

## MQTT e Home Assistant (facoltativi)

Il controllo funziona da solo, senza MQTT. MQTT si attiva impostando `MQTT_BROKER_URI` in
`main/secrets.h` (es. `mqtt://192.168.1.10`); se è vuoto resta spento.

Topic pubblicati ogni 5 s (base `ems/<device_id>/`, default `kc868_a6_001`):

| Topic | Unità |
|---|---|
| `sensor/grid_power` | W (positivo prelievo, negativo immissione) |
| `sensor/pv_power` | W |
| `sensor/house_power` | W |
| `sensor/voltage` | V |
| `sensor/grid_import_kwh`, `sensor/grid_export_kwh`, `sensor/pv_kwh` | kWh |
| `relay/<n>/state` | ON / OFF |
| `status` | online / offline (last will) |

All'avvio vengono pubblicati i messaggi di discovery (`homeassistant/...`): i sensori compaiono da
soli in Home Assistant. I relè 1–6 sono tutti gestiti dal controllo delle prese e ignorano i
comandi MQTT: le modalità si cambiano dalla pagina web.

## Anteprime dell'OLED sul PC

[`tools/oled_preview`](../../tools/oled_preview) compila per il PC il codice di disegno del firmware
e trasforma i fotogrammi in GIF/PNG. Vedi il suo [README](../../tools/oled_preview/README.md).

## Backup del firmware di fabbrica

Prima di caricare il firmware la prima volta puoi salvare quello originale della scheda:

```powershell
python -m esptool --port COM6 -b 230400 read-flash 0 0x400000 backup\kc868a6_factory_4MB.bin
```

e ripristinarlo più avanti con `write-flash 0 backup\kc868a6_factory_4MB.bin`. La cartella
`backup/` è ignorata da git.
