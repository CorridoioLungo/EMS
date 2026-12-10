# Uso: pagina web, parametri, simulazione

[English](../en/USAGE.md)

Apri `http://<indirizzo-della-scheda>/` da qualunque dispositivo sulla rete di casa. L'indirizzo è
sul display (pagina *DISPOSITIVO*) e nell'elenco dei dispositivi del router. La pagina si aggiorna
da sola.

<img src="../images/web_ui_full.png" width="560" alt="Pagina web completa in simulazione">

## Sezioni

| Sezione | Significato |
|---|---|
| **Rete / Fotovoltaico / Consumo casa** | potenza di rete (verde con *immissione*, rosso con *prelievo*), produzione FV, consumo della casa. *Stato* è lo stato del controllo, *uptime* il tempo dall'accensione |
| **Prese** | priorità, nome, stato (*PROVA*, *ACCESA*, *ACCESA (misura)*, *spenta*, *non assorbe*, *non usata*), potenza misurata, modalità **AUTO / OFF / ON**, **Rimisura** (dimentica la potenza e la misura di nuovo) |
| **Eventi** | le ultime 12 decisioni del controllo, la più recente in alto, con il tempo dall'accensione |
| **Configura prese** | quali prese sono usate, nomi e priorità (1 = la più importante). **Salva prese** salva |
| **Simulazione** | prove al banco senza misuratori (sotto) |
| **Parametri** | i parametri della tabella sotto. **Salva** salva, **Ripristina default** rimette i valori di fabbrica |
| **Display** | **Acceso / Spento** accende o spegne il display; la scelta resta salvata. Durante la configurazione del WiFi il display si accende comunque, perché mostra la password della rete della scheda |
| **Blackout** | i blackout: inizio, fine, durata, e lo stato dell'orologio (pila OK, senza pila…). **Cancella storico** li cancella. Dettagli in [FIRMWARE.md](FIRMWARE.md#storico-dei-blackout) |
| **Misuratori SDM120M** | stato dei due misuratori, tensione, contatori di energia e *Cambio ID Modbus* |
| **Rete WiFi** (link in alto) | cambia la rete di casa ([INSTALLAZIONE.md](INSTALLAZIONE.md)) |

## Parametri

Salvati in NVS (restano dopo un riavvio e dopo un aggiornamento del firmware). Il loro ruolo è
spiegato in [CONTROLLO.md](CONTROLLO.md).

| Nella pagina | Nome | Default | Significato |
|---|---|---|---|
| Margine accensione | `margin_w` | 200 W | surplus richiesto oltre la potenza misurata della presa per accenderla |
| Ritardo accensione | `on_delay_s` | 60 s | per quanto deve durare il surplus prima di accendere |
| Soglia prelievo spegnimento | `off_import_w` | 100 W | prelievo oltre il quale si spegne una presa |
| Ritardo spegnimento | `off_delay_s` | 30 s | per quanto deve durare il prelievo prima di spegnere |
| Minimo acceso | `min_on_s` | 300 s | tempo minimo di accensione |
| Minimo spento | `min_off_s` | 300 s | tempo minimo di spegnimento, anche in modalità ON: nel frattempo lo stato dice "spenta, pronta tra N min" |
| Distacco immediato oltre | `shed_w` | 2900 W | prelievo oltre il quale si stacca subito (contatore da 3 kW) |
| Riprova presa che non assorbe dopo | `idle_retry_s` | 1800 s | attesa prima di riprovare una presa che non assorbiva |
| Surplus minimo per provare una presa nuova | `probe_min_w` | 200 W | surplus minimo per provare una presa mai misurata |
| Verso misuratore rete / FV | `grid_sign` / `pv_sign` | 1 | −1 inverte il verso di un misuratore |

Prese di default: nessuna usata, nomi "Presa 1"…"Presa 6", priorità 1…6, modalità AUTO, potenza da
misurare.

"Ripristina default" rimette i parametri ma conserva le prese (nomi, priorità, potenze misurate) e
lo stato della simulazione. Per cancellare tutto: `idf.py -p COMx erase-flash`, poi ricaricare il
firmware (andrà reimpostata anche la rete WiFi).

## Prove al banco (simulazione)

Basta la KC868-A6 alimentata a 12 V e collegata al WiFi. **I relè scattano davvero: non collegare
carichi durante queste prove.**

1. *Configura prese*: spunta le prese da provare, dai nome e priorità, **Salva prese**.
2. *Simulazione*: spunta **attiva**, imposta FV, consumo casa senza prese (*Casa*) e la potenza che
   ogni presa assorbe quando è accesa (0 = presa vuota, *Non assorbe* = apparecchio spento).
   **Applica**.
3. Per prove veloci accorcia i tempi in *Parametri* (es. ritardi 10 s, minimi 20 s); a fine prova
   premi **Ripristina default**.
4. Guarda *Prese* ed *Eventi* (e il display): ogni presa viene provata e misurata in ordine di
   priorità, lo scambio, lo spegnimento sul prelievo, il distacco oltre 2900 W.
5. Disattiva la simulazione: le potenze misurate in simulazione vengono cancellate.

Gli screenshot di questo repository sono stati fatti così, con FV 2600 W, casa 350 W e quattro
prese (1200, 0, 450 e 250 W).

## Verifiche sull'impianto

1. Con i carichi scollegati, la pagina mostra entrambi i misuratori *OK*.
2. Verso della potenza: con il FV che produce e la casa che consuma poco, *Rete* è negativa
   (immissione) e *Fotovoltaico* positivo. Altrimenti imposta `grid_sign` / `pv_sign` a −1.
3. *Consumo casa* è plausibile (rete + FV).
4. Collega i carichi, abilita le prese e lascia che la scheda le provi: le potenze misurate devono
   corrispondere ai carichi.
5. Verifica il distacco accendendo a mano carichi oltre il limite del contatore.

## MQTT e Home Assistant

Facoltativi. Nel riquadro *MQTT / Home Assistant* inserisci l'indirizzo del broker (es.
`mqtt://192.168.1.10`), utente e password e premi *Salva e collega*: il riquadro mostra se la scheda è
collegata, e in Home Assistant compare un dispositivo con misure, prese (modalità, stato, potenza
misurata, rimisura, usata, nascosta, nome, priorità) e parametri.

Nello stesso riquadro, **Copia plancia** (o *scarica*) prende la plancia *Prese* pronta: in Home
Assistant crea una plancia nuova da zero, apri l'*Editor di configurazione grezza*, incolla e
salva. Mostra un riquadro per presa con stato, potenza e pulsanti Auto / Spento / Acceso, e sotto
le impostazioni di tutte le prese. Dettagli in
[FIRMWARE.md](FIRMWARE.md#mqtt-e-home-assistant-facoltativi) e in
[tools/home_assistant](../../tools/home_assistant).
