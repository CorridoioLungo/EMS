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
| `meter.c` | lettura dei due misuratori (SDM120M o DAC1100 V2, riconosciuti da soli), oppure simulazione |
| `controller.c` | controllo delle prese: priorità, prova e misura, scambio, distacco ([CONTROLLO.md](CONTROLLO.md)) |
| `relay.c` | relè tramite il PCF8574 (I2C 0x24) |
| `ssd1306.c` | driver OLED di base (inizializzazione, testo) |
| `ssd1306_fb.c` | invio del framebuffer, solo le colonne cambiate |
| `boot_anim.c`, `boot_stages.c` | animazione di accensione legata alle fasi reali dell'avvio ([DISPLAY.md](DISPLAY.md)) |
| `ui_pages.c` | pagine a rotazione, viste delle azioni e schermata di configurazione; display acceso/spento |
| `power_log.c` | storico dei blackout: battito, riconoscimento all'avvio, ora da internet (SNTP) |
| `ds1307.c` | orologio DS1307 della scheda: ora (UTC) e RAM alimentata dalla pila |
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
| POST | `/api/display` | display acceso (`on=1`) o spento (`on=0`); resta salvato |
| GET | `/api/power` | storico dei blackout e stato dell'orologio |
| POST | `/api/power/clear` | cancella lo storico dei blackout |
| GET | `/ha/dashboard.yaml` | plancia *Prese* per Home Assistant, nella lingua del firmware |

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
| Tensione rete | sensor, V | una volta al minuto, subito se cambia di almeno 3 V |
| Energia prelevata, Energia immessa, Energia prodotta | sensor, kWh | `total_increasing`: utilizzabili nella dashboard Energia |
| Stato, Ultimo evento | sensor | testo dello stato del controllo e dell'ultimo evento |
| Distacco, Problema misure | binary_sensor | distacco in corso; misuratori non letti |
| *&lt;presa&gt;* modalità | select | AUTO / OFF / ON, cambia la modalità della presa |
| *&lt;presa&gt;* accesa | binary_sensor | relè chiuso |
| *&lt;presa&gt;* stato | sensor | non usata, in prova, in misura, accesa, non assorbe, spenta, spenta, pronta tra N min (minimo spento) |
| *&lt;presa&gt;* potenza | sensor, W | potenza misurata, 0 finché non è misurata |
| *&lt;presa&gt;* pronta tra | sensor, min | minuti prima che la presa spenta possa riaccendersi (minimo spento), 0 = pronta |
| *&lt;presa&gt;* rimisura | button | dimentica la potenza misurata |
| *&lt;presa&gt;* usata | switch | come *Usata* della pagina web (*configurazione*) |
| *&lt;presa&gt;* nascosta | switch | la nasconde nella plancia *Prese*; vale solo per Home Assistant (*configurazione*) |
| *&lt;presa&gt;* nome | text | nome della presa, max 19 byte (*configurazione*) |
| *&lt;presa&gt;* priorità | number | 1–6, 1 = più importante (*configurazione*) |
| i 9 parametri del controllo | number | nella sezione *configurazione*; stessi limiti della pagina web |
| Display | switch | accende o spegne il display |
| Ultimo blackout, Fine ultimo blackout | sensor, timestamp | inizio e fine dell'ultimo blackout |
| Durata ultimo blackout | sensor, s | la sua durata |
| Blackout registrati | sensor | blackout nello storico (*diagnostica*) |

Compaiono tutte e 6 le prese, anche quelle non usate, con il loro nome. Gli ID delle entità sono
fissi (`select.ems_kc868_a6_presa_1_modalita`, `switch.ems_kc868_a6_presa_1_usata`, …, fino a
`…_presa_6_…`), uguali in italiano e in inglese e uguali a quelli della versione ESPHome
([ESPHOME.md](ESPHOME.md)), e non cambiano quando una presa viene rinominata. Home Assistant li
assegna quando l'entità compare la prima volta: chi aveva già il dispositivo con i vecchi ID
(`select.ems_load1_mode`…) li tiene finché non lo rimuove dall'integrazione MQTT. La plancia pronta con tutte le prese è in
[`tools/home_assistant`](../../tools/home_assistant). Il verso dei misuratori (`grid_sign`, `pv_sign`) si cambia solo dalla
pagina web.

**Topic** (base `ems/<id>/`, dove `<id>` è `ems_` seguito dalle ultime 6 cifre esadecimali del MAC
della scheda, mostrato nella pagina web):

| Topic | Verso | Contenuto |
|---|---|---|
| `status` | scheda → | `online` / `offline` (last will, retained) |
| `sensor/<nome>` | scheda → | numero, ogni 5 s (`voltage` ogni minuto): `grid_power`, `pv_power`, `house_power`, `voltage`, `grid_import_kwh`, `grid_export_kwh`, `pv_kwh` |
| `ctrl` | scheda → | JSON `{"status","event","shedding","measure"}`, quando cambia |
| `load/<n>` | scheda → | JSON `{"mode","on","state","power","enabled","hidden","name","priority"}` della presa n (1–6), quando cambia |
| `params` | scheda → | JSON con tutti i parametri, quando cambia |
| `load/<n>/mode/set` | → scheda | `AUTO`, `OFF` o `ON` |
| `load/<n>/forget` | → scheda | qualunque contenuto: rimisura la presa |
| `load/<n>/enabled/set` | → scheda | `ON` o `OFF`: presa usata o no |
| `load/<n>/hidden/set` | → scheda | `ON` o `OFF`: nascosta nella plancia di HA |
| `load/<n>/name/set` | → scheda | nuovo nome (caratteri `" \ < > &` sostituiti da spazi) |
| `load/<n>/priority/set` | → scheda | da `1` a `6` |
| `param/<nome>/set` | → scheda | nuovo valore (es. `param/margin_w/set` → `250`); valori fuori limite ignorati |
| `power` | scheda → | JSON `{"count","start","end","duration_s","start_approx_s","rtc","time_valid"}`, orari ISO in UTC, `null` se sconosciuti |
| `display` | scheda → | `ON` / `OFF` |
| `display/set` | → scheda | `ON` o `OFF` |

Se manca un misuratore, le sue potenze (e il consumo casa) diventano `None`, cioè *sconosciuto* in
Home Assistant, invece di restare all'ultimo valore; le energie restano all'ultimo valore. Tutto viene ripubblicato anche ogni 5 minuti e a ogni ricollegamento.

## Storico dei blackout

La scheda registra **a che ora è mancata la corrente e a che ora è tornata** (ultimi 20 blackout).
Usa l'orologio DS1307 della scheda, con o senza la sua pila CR1220, e l'ora presa da internet
(SNTP, `pool.ntp.org`).

1. **Ora.** Appena c'è internet la scheda prende l'ora e la scrive nel DS1307. All'accensione, se
   il DS1307 sta ancora contando (pila presente), l'ora è valida subito.
2. **Battito.** Finché l'ora è valida la scheda annota "sono viva alle …" ogni 10 s nella RAM del
   DS1307 (alimentata dalla pila, non si consuma) e, finché la pila non ha dato prova di
   funzionare, ogni 60 s in NVS (circa 1440 scritture al giorno: usura trascurabile).
3. **All'avvio**, se il motivo è accensione o calo di tensione, è stato un blackout: inizio =
   ultimo battito, fine = ora dell'avvio (subito con la pila; senza, appena arriva l'ora da
   internet). Riavvii software, crash e watchdog non sono blackout.

| Situazione | Inizio | Fine |
|---|---|---|
| Pila presente e funzionante | ±10 s | esatta, subito |
| Senza pila, internet al ritorno | ±60 s | esatta, quando arriva l'ora |
| Senza pila e senza internet | ±60 s | "in attesa dell'ora" finché non torna internet |

- La pila conta come funzionante solo dopo che l'orologio ha contato da solo per almeno 2 minuti a
  scheda spenta: anche il tasto reset e il caricamento del firmware via USB sono "accensioni", ma
  il DS1307 resta alimentato dalla scheda e conta anche senza pila.
- Tasto reset e caricamento del firmware vengono registrati come blackout di pochi secondi; si
  cancellano dalla pagina web.
- Gli orari si salvano in UTC; il display mostra l'ora italiana con l'ora legale (`POWER_LOG_TZ` in
  `power_log.h`), la pagina web quella del telefono.
- Senza pila la scheda tecnica del DS1307 chiede di collegare VBAT a massa; lasciato scollegato il
  chip potrebbe non rispondere e la pagina mostra "orologio non trovato". Lo storico funziona lo
  stesso, con la NVS.

Dove si vede: pagina **BLACKOUT** sul display (solo se c'è almeno un blackout), sezione
*Blackout* nella pagina web, sensori in Home Assistant. Il modulo è stato scritto a parte; la logica e
una simulazione di molti avvii sono provate sul PC ([`tools/power_log_test`](../../tools/power_log_test)).
Provati sulla scheda: DS1307 (0x68), ora da internet, reset e un vero blackout di qualche minuto.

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
