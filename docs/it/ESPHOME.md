# Versione ESPHome

[English](../en/ESPHOME.md)

In [`esphome/`](../../esphome) c'è una seconda versione del firmware, fatta con
[ESPHome](https://esphome.io), **accanto** a quella ESP-IDF in [`firmware/`](../../firmware), che
resta la versione principale. Sulla scheda ne gira una sola alla volta: si passa dall'una all'altra
ricaricando il firmware via USB.

Fa le stesse cose del controllo ESP-IDF e in più:

- si collega a Home Assistant con l'**API nativa** di ESPHome (niente broker MQTT);
- gestisce una **batteria** (facoltativa) che si carica prima delle prese;
- si aggiorna via WiFi (OTA) dalla dashboard ESPHome di Home Assistant.

## Cosa c'è

| File | Contenuto |
|---|---|
| `ems-kc868-a6.yaml` | configurazione della KC868-A6: WiFi, API, I2C, RS485, entità, parametri, display |
| `load.yaml` | una presa (relè sul PCF8574 e le sue entità), inclusa 6 volte |
| `lang/it.yaml`, `lang/en.yaml` | nomi delle entità; si sceglie la lingua nel blocco `packages:` |
| `components/ems/` | componente esterno in C++: lettura dei misuratori e logica delle prese |
| `components/ems_oled/` | display OLED: animazione di avvio e pagine, con lo stesso codice del firmware ESP-IDF |
| `secrets.example.yaml` | modello di `secrets.yaml` (credenziali, mai pubblicato) |

Il componente `ems` è il porting di `meter.c` e `controller.c`:

- **misuratori**: Modbus RTU su RS485 (UART2, GPIO27/14, 2400 8N1), ID 1 rete e ID 2 FV, una
  richiesta alla volta senza bloccare il resto. Il modello si riconosce da solo come nel firmware
  ESP-IDF: frequenza plausibile in `0x0046` → SDM120M, in `0x0030` → DAC1100 V2; le energie si
  leggono da `0x0048` (SDM120M) o `0x0500` (DAC1100). Se un misuratore smette di rispondere viene
  riconosciuto di nuovo quando torna;
- **prese**: la stessa logica di [CONTROLLO.md](CONTROLLO.md), con gli stessi tempi e soglie:
  priorità, ritardi di accensione e spegnimento, tempi minimi, distacco oltre il limite del
  contatore, misura automatica della potenza di ogni presa, scambio con prese meno importanti,
  "non assorbe" con nuovo tentativo, misura interrotta da un prelievo esterno.

## Il display

Il componente `ems_oled` disegna con **lo stesso codice** del firmware ESP-IDF: `ui_pages.c`,
`boot_anim.c` e la parte di formattazione di `power_log.c` sono copie identiche di quelle in
`firmware/main`, compilate con `EMS_DRAW_ONLY` (solo il disegno, senza la parte FreeRTOS). Quindi
animazione di accensione, pagine a rotazione, viste delle azioni e icone sono pixel per pixel
quelle di [DISPLAY.md](DISPLAY.md). Come nel firmware ESP-IDF al display si mandano solo le
colonne cambiate, a pezzi di al massimo 12 ms per non rallentare il resto.

Le differenze sono solo nei dati:

- la terza lettera dell'animazione e la pagina *Dispositivo* mostrano **HA** (connessione di Home
  Assistant all'API) invece di MQTT; Home Assistant ha 20 s per collegarsi invece di 10;
- la pagina *BLACKOUT* non compare: lo storico dei blackout non c'è in questa versione;
- durante la configurazione del WiFi (rete di emergenza accesa e nessuna connessione) compare la
  pagina con nome e password della rete `EMS-KC868-A6`.

Se si cambia il disegno in `firmware/main`, va ricopiato con `python tools/esphome_sync.py`
(`--check` controlla soltanto); la compilazione ESPHome avvisa se le copie sono diverse.

## La batteria

La batteria non è ancora scelta, quindi il supporto è generico: il componente legge da Home
Assistant due sensori, che vanno indicati in alto in `ems-kc868-a6.yaml`:

```yaml
substitutions:
  battery_soc_entity: sensor.batteria_soc         # stato di carica, %
  battery_power_entity: sensor.batteria_potenza   # W, > 0 in carica, < 0 in scarica
```

Se l'integrazione della batteria usa il verso opposto, basta un sensore template in Home Assistant
(o `filters: - multiply: -1` sul sensore `battery_power` nel YAML). Se le entità non esistono la
batteria è ignorata e tutto funziona come senza.

Regola: **prima si carica la batteria**.

- Sotto la soglia `SOC batteria per dare il surplus alle prese` (default 95%) la potenza con cui la
  batteria si sta caricando **non** conta come surplus: le prese prendono solo quello che finisce
  comunque in rete (batteria già alla massima potenza di carica). Con un inverter ibrido che non
  immette, di solito vuol dire nessuna presa finché la batteria non è carica. Lo stato è `Carica
  batteria`.
- Dalla soglia in su la carica conta come surplus: le prese si accendono e la batteria prende quello
  che avanza. Si torna a "prima la batteria" quando il SOC scende sotto soglia meno `Isteresi SOC
  batteria` (default 5%). Il sensore binario `Batteria carica, surplus alle prese` mostra in che
  fase si è.
- La **scarica** conta sempre come prelievo: le prese non svuotano mai la batteria; se la batteria
  inizia a scaricarsi per tenerle accese, vengono spente come per un prelievo dalla rete.
- Il **distacco** guarda solo il prelievo reale dalla rete (il limite è quello del contatore).
- Il consumo della casa, usato per misurare le prese, diventa `rete + FV − batteria`: se l'inverter
  compensa un carico appena acceso caricando meno, la misura resta giusta.

Si presume che il misuratore FV misuri solo il fotovoltaico e quello di rete lo scambio col
contatore. Quando la batteria sarà scelta, se comunica in Modbus si potrà leggerla direttamente
dalla scheda (stesso bus o `modbus_controller` di ESPHome) al posto dei sensori di Home Assistant.

## Compilare e caricare

Serve ESPHome (provato con 2026.11.2): o l'add-on **ESPHome Device Builder** di Home Assistant,
o sul PC:

```powershell
python -m venv .venv-esphome
.venv-esphome\Scripts\pip install esphome
```

1. In `esphome/` copia `secrets.example.yaml` in `secrets.yaml` e scrivi rete WiFi, password e una
   chiave dell'API nuova (il comando per generarla è nel file). `secrets.yaml` è in `.gitignore`.
2. Scegli la lingua (`lang/it.yaml` o `lang/en.yaml`) e le entità della batteria.
3. La prima volta via USB (sostituisce il firmware ESP-IDF):

   ```powershell
   cd esphome
   ..\.venv-esphome\Scripts\esphome run ems-kc868-a6.yaml --device COM7
   ```

   Le volte successive basta `esphome run ems-kc868-a6.yaml` e scegliere l'aggiornamento via WiFi.
4. In Home Assistant compare il dispositivo `EMS KC868-A6` (Impostazioni → Dispositivi → ESPHome):
   confermalo e inserisci la chiave dell'API.

Su Windows la compilazione si ferma al link (`ldgen.py: error: unrecognized arguments`) se il
percorso della cartella contiene spazi (es. `diy project`): è un limite di ESP-IDF. In quel caso
copia `esphome/` in una cartella senza spazi (es. `C:\ems-esphome`) e compila da lì.

Con l'add-on: copia la cartella `esphome/` in `/config/esphome/ems/` e aggiungi `ems-kc868-a6.yaml`;
i percorsi (`components`, `load.yaml`, `lang/`) sono relativi al file.

Per tornare al firmware ESP-IDF: `idf.py -p COM7 -b 230400 flash` da `firmware/`
([FIRMWARE.md](FIRMWARE.md)).

## Primo avvio

- Senza WiFi la scheda apre la rete `EMS-KC868-A6` (password `ap_password` di `secrets.yaml`) con la
  pagina per scegliere la rete di casa.
- Tutte le prese partono **non usate**: attiva `Presa n usata` per quelle con qualcosa collegato,
  come nel firmware ESP-IDF. Le potenze misurate dal firmware ESP-IDF non vengono portate: le prese
  vengono provate di nuovo.
- Se le potenze hanno il segno sbagliato usa `Inverti verso misuratore rete` / `FV` (sono il
  `grid_sign` / `pv_sign` del firmware ESP-IDF).

## Home Assistant

Entità principali (nomi in italiano; con `lang/en.yaml` in inglese):

| Entità | Cosa |
|---|---|
| Potenza rete, Potenza FV, Consumo casa | W; rete > 0 prelievo, < 0 immissione |
| Surplus per le prese | il surplus che la logica usa, batteria compresa |
| Energia prelevata / immessa / prodotta | kWh, adatte alla dashboard Energia |
| Tensione rete, Corrente rete/FV, Frequenza | misure; la tensione una volta al minuto, subito se cambia di almeno 3 V |
| Stato, Ultimo evento | come la pagina web del firmware ESP-IDF |
| Distacco, Problema misure | sensori binari |
| Modello misuratore rete/FV, Errori Modbus | diagnostica |
| Presa n modalità / usata / priorità / nome | comandi (AUTO, OFF, ON) e configurazione |
| Presa n accesa / stato / potenza, Presa n rimisura | stato della presa e "dimentica la potenza" |
| parametri del controllo, soglie della batteria | numeri modificabili, salvati nella scheda |
| Display | accende o spegne l'OLED |

La scheda ha anche una pagina web (`web_server` di ESPHome) con tutte le entità.

**Plancia "Prese"**: è la stessa del firmware ESP-IDF,
[`tools/home_assistant/prese_dashboard.yaml`](../../tools/home_assistant/prese_dashboard.yaml)
(o `.en.yaml` per i testi in inglese). Gli entity_id sono quelli che Home Assistant dà a questa
versione compilata in italiano (`select.ems_kc868_a6_presa_1_modalita`…), e il firmware ESP-IDF
usa gli stessi via MQTT; solo la versione ESPHome compilata in inglese ha ID diversi e usa
`prese_dashboard.esphome.en.yaml`. Passando da un firmware all'altro rimuovi prima, in Home
Assistant, il dispositivo dell'altro: altrimenti i nuovi ID finiscono con `_2`. ESPHome non può
fissare i propri ID: se aggiungendo il dispositivo scegli una stanza, Home Assistant la mette
negli ID (`sensor.garage_ems_kc868_a6_stato`), e lo stesso vale per un nome del dispositivo
cambiato prima. Aggiungilo senza stanza e assegnala dopo, oppure genera la plancia per i tuoi ID:
`python tools/home_assistant/gen_dashboard.py --device garage_ems_kc868_a6` (scrive
`prese_dashboard.custom.yaml`). La plancia ha
anche una vista *Energia* con le schede della plancia Energia di Home Assistant.

**Plancia Energia**: Home Assistant la configura solo dalle sue impostazioni (Impostazioni →
Plance → Energia): rete elettrica = `Energia prelevata` (consumo) e `Energia immessa` (restituita
alla rete), pannelli solari = `Energia prodotta`. Quando ci sarà la batteria, nella sezione
*Accumulo domestico* vanno i suoi sensori di energia in carica e in scarica (kWh), che fornisce la
sua integrazione.

## Differenze dal firmware ESP-IDF

- Home Assistant tramite l'API nativa invece di MQTT (stessi entity_id per le prese e i sensori
  della plancia).
- Non ci sono la simulazione, lo storico dei blackout (DS1307), la pagina web propria con il
  cambio di ID dei misuratori e la scelta della rete WiFi dal telefono con la pagina dell'EMS (c'è
  quella di ESPHome).
- Batteria e "Surplus per le prese" ci sono solo qui.
- I testi degli eventi seguono la lingua scelta; il log seriale è in italiano.
