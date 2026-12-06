# Installazione

[English](../en/INSTALLATION.md)

> ⚠️ Lavorare sull'impianto elettrico è pericoloso. La linea che arriva dal contatore di scambio è
> a monte del generale di casa e resta in tensione anche con il generale aperto. I lavori nel quadro
> vanno fatti da un elettricista abilitato.

## Cosa serve

Vedi [DISTINTA.md](DISTINTA.md). In breve: una Kincony KC868-A6, due misuratori Eastron SDM120M, un
contattore modulare per ogni carico grosso, un alimentatore 12 V da guida DIN, un magnetotermico
2 A per i circuiti ausiliari e un po' di doppino per la RS485.

## Sequenza di lavoro

1. Carica il firmware ([FIRMWARE.md](FIRMWARE.md)) e collega la scheda al WiFi (sezione
   successiva). Provala in simulazione al banco ([USO.md](USO.md)) prima di avvicinarti al quadro.
2. Monta su guida DIN: SDM120M RETE, SDM120M FV, contattori, alimentatore 12 V, magnetotermico 2 A.
3. Cabla i due SDM120M in serie sulla fase delle rispettive linee, come in
   [CABLAGGIO.md](CABLAGGIO.md) ("L in" verso la sorgente).
4. Cabla la bobina di ogni contattore attraverso il contatto NO di un relè della A6.
5. Collega il bus RS485: A con A, B con B, in cascata A6 → SDM RETE → SDM FV.
6. Prima accensione con **un solo** SDM120M sul bus: dagli l'ID Modbus 2 dalla pagina web (sezione
   "Misuratori SDM120M", *Cambio ID Modbus* da 1 a 2). Poi collega l'altro, che resta con l'ID 1
   di fabbrica.
7. Verifica i misuratori (sotto), poi abilita le prese dalla pagina web e lascia che la scheda le
   provi.

## Primo avvio: collegare la scheda al WiFi

<img src="../images/oled_setup.png" width="640" alt="Schermate di configurazione sull'OLED: in attesa del telefono, telefono collegato, collegata alla rete di casa">

1. Al primo avvio, se non conosce nessuna rete di casa, la scheda accende una sua rete
   `EMS-xxxx`. Nome e password (8 cifre, sempre le stesse per quella scheda) compaiono sul display.
2. Collega il telefono a quella rete: la pagina di configurazione si apre da sola. Se non si apre,
   vai a `http://192.168.4.1/wifi`.
3. Scegli la rete di casa, inserisci la password, premi **Collega**. In al massimo 40 s la scheda si
   collega; il display mostra **WIFI OK** e l'indirizzo, es. `http://192.168.1.57`.
4. Ricollega il telefono alla rete di casa e apri quell'indirizzo: da lì si configurano prese,
   priorità e parametri. La rete `EMS-xxxx` si spegne da sola dopo un minuto.

<img src="../images/web_wifi_setup.png" width="340" alt="Pagina di configurazione WiFi">

La rete della scheda si riaccende anche:
- tenendo premuto il tasto **USER** della A6 per 5 s (per cambiare rete);
- se la rete di casa non risponde per 3 minuti. Mentre è accesa, la scheda riprova la rete di casa
  ogni 2 minuti se nessun telefono è collegato, così dopo un blackout torna a posto da sola quando
  il router si riaccende.

La rete si può cambiare anche dalla pagina web: link **Rete WiFi** in alto a destra.
Il controllo delle prese funziona sempre, anche durante la configurazione e senza WiFi.

`firmware/main/secrets.h` può ancora contenere una rete (comodo durante lo sviluppo): viene usata
solo finché non ne è stata salvata una dalla pagina `/wifi`.

## Verifica dei misuratori

Con gli SDM120M non c'è nulla da calibrare: sono misuratori di energia di classe 1 che forniscono
direttamente potenza attiva, tensione, corrente ed energia via Modbus.

1. **Rispondono entrambi**: la pagina web mostra *Rete (ID 1): OK · FV (ID 2): OK*. I valori
   coincidono con quelli sui display dei misuratori.
2. **Verso della rete**: con il FV in produzione e consumi bassi, **Rete** deve essere negativa
   (immissione, in verde). Se è positiva, imposta *Verso misuratore rete* (`grid_sign`) a −1 dalla
   pagina web, oppure inverti L in / L out.
3. **Verso del FV**: **Fotovoltaico** deve essere positivo mentre produce. Altrimenti imposta
   `pv_sign` a −1.
4. **Bilancio**: consumo casa = rete + FV deve essere positivo e plausibile. Prova rapida: accendi un
   carico noto (es. un boiler da 1,5 kW) e verifica che il consumo casa salga di circa 1,5 kW.
5. **Confronto con i contatori ufficiali**: dopo qualche giorno l'energia immessa letta dal
   misuratore RETE e quella prodotta letta dal misuratore FV devono essere vicine ai contatori del
   distributore (qualche percento di differenza è normale).

## Checklist di sicurezza

1. Seziona a monte prima di lavorare sulla linea di scambio (il generale di casa non basta).
2. Rimetti i coprimorsetti piombabili degli SDM120M.
3. Tieni separati fisicamente i cavi di potenza e il doppino RS485.
4. Verifica che con la A6 spenta i carichi restino spenti (contatti NO aperti).
5. Lascia il termostato dei boiler in serie alla resistenza: la scheda decide solo *se* il boiler
   può scaldare.

## Problemi comuni

| Sintomo | Cosa controllare |
|---|---|
| Un SDM120M non risponde | A/B (prova a invertirli), ID Modbus e velocità (di fabbrica 2400 8N1), i due misuratori non devono avere lo stesso ID |
| Potenza con il segno sbagliato | misuratore con L in / L out invertiti: correggi il cablaggio o imposta `grid_sign` / `pv_sign` a −1 |
| La A6 non si avvia dopo aver collegato qualcosa | nulla deve tenere alto IO12 all'accensione (pin di strapping) |
| Una presa risulta sempre "non assorbe" | l'apparecchio è spento o il suo termostato è aperto; controlla il cablaggio della bobina del contattore |
| Il telefono non apre la pagina di configurazione | vai a `http://192.168.4.1/wifi`; alcuni telefoni chiedono di "restare connessi senza internet" |
| All'avvio il display dice che il WiFi è fallito | alcuni router impiegano 20–25 s ad accettare un client: l'animazione aspetta 30 s, poi la scheda continua a provare |
