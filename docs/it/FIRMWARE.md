# Firmware

[English](../en/FIRMWARE.md)

Progetto ESP-IDF in [`firmware/`](../../firmware). C puro, niente Arduino, nessun componente esterno
oltre a ESP-IDF. Il firmware si può compilare in italiano o in inglese (vedi sotto); i commenti nei sorgenti sono in italiano; ogni file inizia con una breve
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

### Lingua: italiano o inglese

Il firmware esiste in due lingue: display, pagine web, eventi, messaggi di errore e nomi delle
entità in Home Assistant. La lingua si sceglie quando si compila, e nel firmware finisce solo
quella. Il log seriale resta in italiano.

- **Italiano** (predefinito): i comandi qui sopra.
- **Inglese**: si compila in una cartella a parte con le impostazioni inglesi:

```powershell
idf.py -B build_en -D SDKCONFIG=build_en/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.en" build
idf.py -B build_en -D SDKCONFIG=build_en/sdkconfig -p COM6 -b 230400 flash
```

Si può anche scegliere con `idf.py menuconfig` → *EMS* → *Lingua / Language*. Nel codice ogni
testo è scritto come `TR("italiano", "english")` ([`main/lang.h`](../../firmware/main/lang.h)): per
cambiare una frase si modificano tutte e due. Sul display una riga contiene 21 caratteri (14
accanto all'icona della presa).

Cambiare lingua non tocca le impostazioni salvate: i nomi delle prese già salvati (es. "Presa 1")
restano quelli; si rinominano dalla pagina web.

### Impostazioni di compilazione

`sdkconfig.defaults`: flash da 4 MB, una sola partizione applicazione grande e 16 socket lwIP (il
server web, il DNS della configurazione WiFi e MQTT ne usano più dei 10 di default).

## Moduli (`firmware/main/`)

| File | Cosa fa |
|---|---|
| `main.c` | ordine di avvio: impostazioni, relè, display + animazione, misure, controllo, WiFi, MQTT, server web, pagine; poi chiama la pubblicazione MQTT una volta al secondo |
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
| `mqtt_manager.c` | client MQTT e discovery di Home Assistant; broker impostato dalla pagina web |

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
| POST | `/api/mqtt` | salva il broker (`uri`, `user`, `pass`; senza `pass` la password resta quella di prima) |

## MQTT e Home Assistant (facoltativi)

Il controllo funziona da solo, senza MQTT. Per collegarlo a Home Assistant servono un broker MQTT
(es. l'add-on *Mosquitto broker*) e l'integrazione MQTT di Home Assistant.

**Impostare il broker.** Nella pagina web, riquadro *MQTT / Home Assistant*: indirizzo
(`mqtt://192.168.1.10`, oppure `mqtts://` per TLS), utente e password, poi *Salva e collega*. La scheda si
collega subito e mostra *collegato* oppure l'errore (*broker non raggiungibile*, *utente o
password rifiutati*). Indirizzo vuoto = MQTT spento. I valori restano salvati nella scheda;
`MQTT_BROKER_URI`, `MQTT_USERNAME` e `MQTT_PASSWORD` di `main/secrets.h` servono solo finché non se
ne salva uno dalla pagina. La password non esce mai dalla scheda: la pagina mostra solo se c'è.

**Cosa compare in Home Assistant.** Con il broker collegato la scheda pubblica i messaggi di
discovery (`homeassistant/<tipo>/<id>/<oggetto>/config`, retained) e compare da solo un
dispositivo *EMS KC868-A6*, con il link alla pagina web:

| Entità | Tipo | Note |
|---|---|---|
| Potenza rete, Potenza FV, Consumo casa | sensor, W | rete positiva = prelievo |
| Tensione rete | sensor, V | |
| Energia prelevata, Energia immessa, Energia prodotta | sensor, kWh | `total_increasing`: utilizzabili nella dashboard Energia |
| Stato, Ultimo evento | sensor | testo dello stato del controllo e dell'ultimo evento |
| Distacco, Problema misure | binary_sensor | distacco in corso; misuratori non letti |
| *&lt;presa&gt;* modalità | select | AUTO / OFF / ON, cambia la modalità della presa |
| *&lt;presa&gt;* | binary_sensor | relè chiuso |
| *&lt;presa&gt;* stato | sensor | non usata, in prova, in misura, accesa, non assorbe, spenta |
| *&lt;presa&gt;* potenza misurata | sensor, W | 0 finché non è misurata |
| *&lt;presa&gt;* rimisura | button | dimentica la potenza misurata |
| i 9 parametri del controllo | number | nella sezione *configurazione*; stessi limiti della pagina web |

Compaiono solo le prese usate, con il loro nome; abilitare, disabilitare o rinominare una presa
aggiorna Home Assistant. Il verso dei misuratori (`grid_sign`, `pv_sign`) si cambia solo dalla
pagina web.

**Topic** (base `ems/<id>/`, dove `<id>` è `ems_` seguito dalle ultime 6 cifre esadecimali del MAC
della scheda, mostrato nella pagina web):

| Topic | Verso | Contenuto |
|---|---|---|
| `status` | scheda → | `online` / `offline` (last will, retained) |
| `sensor/<nome>` | scheda → | numero, ogni 5 s: `grid_power`, `pv_power`, `house_power`, `voltage`, `grid_import_kwh`, `grid_export_kwh`, `pv_kwh` |
| `ctrl` | scheda → | JSON `{"status","event","shedding","measure"}`, quando cambia |
| `load/<n>` | scheda → | JSON `{"mode","on","state","power"}` della presa n (1–6), quando cambia |
| `params` | scheda → | JSON con tutti i parametri, quando cambia |
| `load/<n>/mode/set` | → scheda | `AUTO`, `OFF` o `ON` |
| `load/<n>/forget` | → scheda | qualunque contenuto: rimisura la presa |
| `param/<nome>/set` | → scheda | nuovo valore (es. `param/margin_w/set` → `250`); valori fuori limite ignorati |

Si pubblicano solo valori validi: senza misuratore di rete niente valori di rete, senza misuratore
FV niente valori FV. Tutto viene ripubblicato anche ogni 5 minuti e a ogni ricollegamento.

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
