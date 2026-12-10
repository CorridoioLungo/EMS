# EMS – gestione fai-da-te del surplus fotovoltaico su Kincony KC868-A6

[English](README.md) · **Italiano**

<p align="center">
  <img src="docs/images/oled_boot.gif" width="420" alt="Animazione di accensione sull'OLED: la batteria EMS si carica una lettera per ogni fase dell'avvio">
</p>

Una piccola scheda ESP32 nel quadro elettrico che usa il **surplus del fotovoltaico** per alimentare
fino a **6 prese** (boiler, deumidificatore, caricabatterie della bici…) invece di immetterlo in rete,
nell'ordine di priorità che scegli tu, e che **non fa mai scattare il contatore**: se la casa preleva
troppo, stacca la presa meno importante entro 2 secondi.

Non serve dirle cosa c'è attaccato né quanto consuma: la scheda **prova ogni presa, ne misura la
potenza reale** e da lì in poi sa quando ci sta.

**Due firmware, a scelta**, con le stesse funzioni, lo stesso display e la stessa plancia di Home
Assistant:

| | ESP-IDF (`firmware/`) | ESPHome (`esphome/`) |
|---|---|---|
| Home Assistant | **MQTT**, facoltativo, con discovery | **API nativa di ESPHome** |
| In più | pagina web propria, simulazione, storico dei blackout, WiFi dal telefono | **batteria** (SOC e potenza da Home Assistant), aggiornamenti dall'add-on ESPHome |
| Documentazione | [FIRMWARE](docs/it/FIRMWARE.md) | [ESPHOME](docs/it/ESPHOME.md) |

Entrambi funzionano anche senza Home Assistant: il controllo delle prese è tutto sulla scheda.

> **Chi l'ha scritto.** Tutto il firmware, la documentazione, le animazioni del display, gli
> strumenti di anteprima e gli screenshot di questo repository sono stati scritti da **Claude**, il
> modello di intelligenza artificiale di Anthropic, tramite [Claude Code](https://claude.com/claude-code).
> Il proprietario del progetto ha descritto cosa doveva fare il sistema, ha provato ogni versione
> sulla scheda vera e si occupa dell'impianto elettrico. I commit riportano la riga
> `Co-Authored-By: Claude`. Tienine conto leggendo il codice: è stato provato su un solo impianto,
> non è stato rivisto da un elettricista né da un secondo sviluppatore.

## Com'è fatto

| Pagina web (servita dalla scheda) | Configurazione WiFi dal telefono |
|---|---|
| <img src="docs/images/web_ui.png" width="480" alt="Pagina web: rete, fotovoltaico, consumo casa, prese, eventi"> | <img src="docs/images/web_wifi_setup.png" width="300" alt="Pagina di configurazione WiFi con l'elenco delle reti"> |

Il display OLED mostra pagine a rotazione (flussi di potenza, prese, una pagina per presa, stato
del dispositivo) e passa a una vista dedicata quando il controllo sta per fare qualcosa:

| Pagine a rotazione | Azioni in corso |
|---|---|
| <img src="docs/images/oled_pages.gif" width="380" alt="Pagine a rotazione sull'OLED"> | <img src="docs/images/oled_actions.gif" width="380" alt="Viste delle azioni: accensione, misura, spegnimento, distacco, scambio"> |

Altre immagini in [docs/it/DISPLAY.md](docs/it/DISPLAY.md). Gli screenshot sono fatti in
simulazione; i nomi delle reti sono inventati.

## Funzioni

- **Misura**: 2 × misuratori di energia su RS485/Modbus (rete e fotovoltaico), Eastron SDM120M o
  DAC1100 V2, riconosciuti da soli.
  Potenza attiva vera, energia prelevata e immessa separate, niente da calibrare.
- **6 prese per priorità**, ognuna AUTO / OFF / ON dalla pagina web.
- **Potenza imparata da sola**: ogni presa viene provata una volta e misurata (mediana di 60
  campioni confrontata con un riferimento preso prima dell'accensione). Una presa che non assorbe
  (vuota, apparecchio spento, boiler già caldo) viene riconosciuta e riprovata dopo 30 minuti.
- **Scambio di priorità**: se una presa più importante ci sta solo spegnendo quelle meno
  importanti, la scheda le scambia.
- **Distacco**: oltre 2900 W di prelievo (contratto da 3 kW) la presa meno importante viene staccata
  entro 2 s, anche se è in ON manuale.
- **Niente sfarfallii**: ritardi di accensione e spegnimento, tempi minimi di acceso e spento, così
  i contattori non battono.
- **Sicurezza in caso di guasto**: nessuna lettura valida della rete per 10 s → tutte le prese in
  AUTO spente. Scheda spenta → relè aperti.
- **Funziona senza rete**: il controllo non ha bisogno né di WiFi né di MQTT.
- **WiFi configurato dal telefono**: al primo avvio la scheda accende la sua rete `EMS-xxxx`; la
  password è sul display e la pagina di configurazione si apre da sola.
- **Pagina web** con valori in tempo reale, configurazione delle prese, parametri, registro eventi e
  **simulazione** per provare tutto al banco senza misuratori.
- **Display OLED** con animazione di accensione legata alle fasi vere dell'avvio, pagine a
  rotazione e viste delle azioni in corso.
- **Home Assistant** (facoltativo): via MQTT con discovery (ESP-IDF) o API nativa (ESPHome), con
  una plancia pronta per le prese e la vista Energia ([tools/home_assistant](tools/home_assistant)).
- **Storico dei blackout**: a che ora è mancata la corrente e quando è tornata, su display,
  pagina web e Home Assistant.
- **Display acceso/spento** dalla pagina web o da Home Assistant.

## Come decide

```
surplus = −P_rete                           (quanto si sta immettendo adesso)

ogni secondo:
  nessuna lettura valida della rete da 10 s → spegne tutte le prese in AUTO
  prelievo > 2900 W per 2 s                 → stacca la presa accesa meno importante
  è in corso una misura                     → aspetta (la falserebbe), a meno che il
                                              prelievo non venga da altro: allora la
                                              interrompe e spegne quella presa
  la presa più importante che ci sta
     (surplus ≥ sua potenza + 200 W)        → la accende dopo 60 s
  ci sta solo senza le prese
     meno importanti                        → spegne quelle, aspetta 10 s, la accende
  prelievo > 100 W per 30 s                 → spegne la presa in AUTO meno importante
```

Dettagli, numeri e prove al banco in [docs/it/CONTROLLO.md](docs/it/CONTROLLO.md).

## Hardware

| Componente | Q.tà | Note |
|---|---|---|
| Kincony KC868-A6 (ESP32, 6 relè, RS485, OLED) | 1 | il controllore |
| Eastron SDM120M o DAC1100 V2 (Modbus) | 2 | rete (ID Modbus 1) e FV (ID 2) |
| Contattore modulare 2P 25 A, bobina 230 V | 1 per carico grosso | i relè della scheda comandano le bobine |
| Alimentatore 12 V DIN, magnetotermico 2 A, doppino per RS485 | 1 | |

Elenco completo con prezzi: [docs/it/DISTINTA.md](docs/it/DISTINTA.md) ([CSV](docs/BOM.csv)).
Impianto monofase. Pensato per un contratto da 3 kW; la soglia è un parametro.

## Per iniziare

1. Installa [ESP-IDF v6.1](https://docs.espressif.com/projects/esp-idf/), poi compila e carica:
   ```
   cd firmware
   idf.py build
   idf.py -p COM6 -b 230400 flash
   ```
2. Alimenta la scheda: accende la rete `EMS-xxxx`. Collega il telefono con la password che compare
   sul display, scegli la rete di casa e apri l'indirizzo che il display mostra.
3. Provala al banco: abilita qualche presa e la sezione **Simulazione**, imposta fotovoltaico e
   consumo casa, guarda le prese che vengono provate e misurate.
4. Collega misuratori e contattori ([docs/it/CABLAGGIO.md](docs/it/CABLAGGIO.md)), poi segui
   [docs/it/INSTALLAZIONE.md](docs/it/INSTALLAZIONE.md).

Per la versione ESPHome, al posto del punto 1 e 2: [docs/it/ESPHOME.md](docs/it/ESPHOME.md).

## Documentazione

| | Italiano | English |
|---|---|---|
| Installazione, primo avvio, verifiche | [INSTALLAZIONE](docs/it/INSTALLAZIONE.md) | [INSTALLATION](docs/en/INSTALLATION.md) |
| Cablaggio, pin, registri Modbus | [CABLAGGIO](docs/it/CABLAGGIO.md) | [WIRING](docs/en/WIRING.md) |
| Logica di controllo | [CONTROLLO](docs/it/CONTROLLO.md) | [CONTROL](docs/en/CONTROL.md) |
| Pagina web, parametri, simulazione | [USO](docs/it/USO.md) | [USAGE](docs/en/USAGE.md) |
| Prova sul campo: controlli e registratore | [PROVA_SUL_CAMPO](docs/it/PROVA_SUL_CAMPO.md) | [FIELD_TEST](docs/en/FIELD_TEST.md) |
| Display: animazione e pagine | [DISPLAY](docs/it/DISPLAY.md) | [DISPLAY](docs/en/DISPLAY.md) |
| Distinta componenti | [DISTINTA](docs/it/DISTINTA.md) | [BOM](docs/en/BOM.md) |
| Firmware, compilazione, MQTT, anteprime | [FIRMWARE](docs/it/FIRMWARE.md) | [FIRMWARE](docs/en/FIRMWARE.md) |
| Versione ESPHome con batteria | [ESPHOME](docs/it/ESPHOME.md) | [ESPHOME](docs/en/ESPHOME.md) |
| Cose da fare | [DA_FARE](docs/it/DA_FARE.md) | [TODO](docs/en/TODO.md) |
| Storia del progetto | | [CHANGELOG](docs/CHANGELOG.md) |

Il firmware si compila in **italiano** (predefinito) o in **inglese**: display, pagine web, eventi
e nomi in Home Assistant ([come](docs/it/FIRMWARE.md#lingua-italiano-o-inglese)).

## Struttura del repository

```
firmware/            firmware ESP-IDF con MQTT (main/ = tutti i sorgenti)
esphome/             versione ESPHome con batteria (vedi docs/it/ESPHOME.md)
docs/it, docs/en     documentazione in italiano e in inglese
docs/images          screenshot e animazioni del display
tools/oled_preview   disegna le schermate dell'OLED sul PC (stesso codice C del firmware)
tools/field_log.py   registra la scheda in CSV durante la prova sul campo
tools/power_log_test test dello storico dei blackout sul PC
tools/home_assistant plancia pronta di Home Assistant per le prese
```

## ⚠️ Sicurezza

Questo progetto lavora sull'impianto elettrico. La linea che arriva dal contatore di scambio è a
monte del generale di casa e resta in tensione anche con il generale aperto. Fai fare i lavori nel
quadro a un elettricista abilitato e rispetta le norme. Il software può sbagliare: termostati dei
boiler e magnetotermici restano al loro posto, la scheda decide solo *se* un carico può funzionare.
Uso a tuo rischio.

## Licenza

[GNU GPL v3.0](LICENSE): puoi usarlo, modificarlo e condividerlo; le versioni che distribuisci
devono restare open source con la stessa licenza.
