# Logica di controllo

[English](../en/CONTROL.md)

Implementata in [`firmware/main/controller.c`](../../firmware/main/controller.c), eseguita ogni
secondo sulla KC868-A6. Non dipende da WiFi, MQTT o Home Assistant.

La scheda comanda **6 prese** (relè 1–6), ciascuna con una **priorità**. Non serve dirle cosa c'è
attaccato né quanto consuma: la prima volta prova ogni presa usata, ne misura la potenza reale e da
lì in poi sa quando conviene accenderla. Il valore di targa del carico non viene mai usato.

## Grandezze

- **P_rete**: misuratore SDM120M RETE. Positiva = prelievo, negativa = immissione.
- **P_FV**: misuratore SDM120M FV (produzione).
- **P_casa** = P_rete + P_FV.
- **Surplus** = −P_rete (quanto si sta immettendo).

Basta misurare la rete: un carico acceso fa già parte di P_rete, quindi non serve un misuratore per
presa.

## Configurazione di ogni presa (pagina web)

- **Usata**: le prese non usate restano sempre spente e non vengono provate.
- **Nome**: solo per riconoscerla (max 19 caratteri).
- **Priorità**: 1 = la più importante. Con surplus si accende prima la priorità più alta; con
  prelievo o distacco si spegne prima la più bassa.
- **Modalità**: AUTO (gestita dal controllo), OFF (sempre spenta), ON (sempre accesa, salvo distacco:
  dopo un distacco si riaccende passati `min_off_s` e solo con prelievo sotto `shed_w` − 300 W).
- **Rimisura**: dimentica la potenza misurata; la presa verrà provata di nuovo. Da usare quando si
  cambia il carico attaccato.

## Regole, in ordine di precedenza

1. **Misura assente** (nessuna lettura valida della rete da 10 s): tutte le prese in AUTO vengono
   spente.
2. **Distacco** (limite del contatore): se P_rete supera `shed_w` (default 2900 W) per 2 s, si stacca
   subito la presa accesa con priorità più bassa, senza rispettare il tempo minimo di accensione.
   Prima quelle in AUTO, poi quelle in ON manuale.
3. **Accensione sul surplus**: si sceglie la presa in AUTO, spenta, con priorità più alta che "ci sta":
   - se la sua potenza è già misurata: surplus ≥ potenza + `margin_w` (200 W);
   - se non è mai stata misurata: surplus ≥ `probe_min_w` (200 W). È una **prova**.

   Se una presa importante non ci sta, si passa alla successiva che ci sta. La condizione deve durare
   `on_delay_s` (60 s). Una presa non si riaccende prima di `min_off_s` (300 s).
4. **Scambio di priorità**: se una presa già misurata non ci sta nel surplus, ma ci starebbe spegnendo
   prese **meno importanti** accese (in AUTO, già misurate e accese da almeno `min_on_s`), il
   controllo spegne quelle a priorità più bassa, quante ne bastano, aspetta 10 s e accende quella più
   importante. Anche lo scambio deve essere possibile per `on_delay_s`. Se dopo i 10 s il surplus non
   basta più, lo scambio viene annullato. Le prese spente potranno riaccendersi più tardi, quando ci
   stanno di nuovo.

   Esempio: casa 200 W, presa 3 (priorità 3, 700 W) accesa, presa 1 (priorità 1, 1200 W) spenta.
   Servono 1200 + 200 W di margine = 1400 W. Con FV 1500 W sono disponibili 1300 W: nessuno scambio.
   Con FV 1650 W sono disponibili 1450 W: si spegne la 3 e si accende la 1.
5. **Spegnimento sul prelievo**: se P_rete supera `off_import_w` (100 W) per `off_delay_s` (30 s),
   si spegne la presa in AUTO con priorità più bassa, purché accesa da almeno `min_on_s` (300 s).

## Misura della potenza

Dopo ogni accensione il controllo aspetta 30 s, poi raccoglie 60 campioni di P_casa e ne calcola la
**mediana**. La confronta con la mediana dei secondi precedenti all'accensione (fino a 30), presi
solo dopo l'ultima commutazione di *qualsiasi* presa: altrimenti una presa appena spenta falserebbe
il confronto. Se dall'ultima commutazione sono passati meno di 5 s, la presa viene accesa senza
misurarla. La mediana non viene falsata dai picchi del frigorifero e degli altri carichi.

- **Non assorbe** (aumento sotto il 30% della potenza già nota, o sotto 50 W per una presa mai
  misurata): presa vuota, apparecchio spento o boiler già in temperatura. La presa viene spenta e
  riprovata dopo `idle_retry_s` (30 min). La potenza nota non viene toccata.
- Altrimenti la potenza viene **appresa**: la prima misura la imposta, le successive la aggiornano
  con una media pesata (70% vecchio, 30% nuovo). Il valore è salvato in NVS.
- Se era una prova e alla fine della misura si sta prelevando oltre `off_import_w`: se spegnendo
  prese meno importanti (accese da almeno `min_on_s`) il prelievo si annulla, si spengono quelle;
  altrimenti si spegne subito la presa appena provata, che ora ha una potenza nota e verrà
  riaccesa quando ci sta.
- Mentre è in corso una misura (circa 90 s) non si accendono altre prese e il normale spegnimento
  per prelievo aspetta, perché la misura verrebbe falsata. Il distacco resta sempre attivo.
- **Misura interrotta**: se durante la misura si preleva per motivi che non dipendono dalla presa in
  misura (cala il sole, si accende altro in casa), oltre `off_import_w` per `off_delay_s`, la misura
  viene abbandonata e quella presa viene spenta. La potenza già nota non cambia. Il prelievo che non
  dipende dalla presa è:
  - per una presa già misurata: il prelievo meno la sua potenza nota;
  - per una prova (potenza ignota): il consumo della casa prima dell'accensione meno il FV attuale,
    cioè il prelievo che ci sarebbe senza la presa. Serve il misuratore FV.

  Così una presa grande provata con poco surplus non viene interrotta dal suo stesso consumo:
  decide la fine della prova (vedi sopra). Prova al banco: rimisura di un boiler da 1200 W, FV da
  2000 a 0 W → spento dopo 11 s; lo stesso con una prova; prova di un boiler da 1200 W con 300 W di
  surplus e FV stabile → non interrotta, misurato 1202 W, poi spento per surplus insufficiente.

## Simulazione

Dalla pagina web si attiva la simulazione: P_FV e P_casa (senza prese) si impostano a mano, e per
ogni presa si indica la potenza che assorbe quando è accesa (0 = vuota) e se "non assorbe". Serve a
provare la logica al banco senza misuratori. I relè scattano davvero.

Quando si esce dalla simulazione tutte le potenze misurate vengono cancellate, perché quelle
simulate non valgono per i carichi veri. "Ripristina default" non fa uscire dalla simulazione.

## Prove al banco (dicembre 2026, sulla scheda vera)

Tempi accorciati a 10–20 s, in simulazione: FV 3800 W, casa 300 W, prese 1–3 con 1500, 1100 e
600 W (priorità 1, 2, 3), presa 4 usata ma vuota.

- Prese provate una alla volta in ordine di priorità: misurati 1497, 1091 e 606 W.
- Presa 4: provata con 284 W di surplus, riconosciuta "non assorbe" (+5 W) e spenta, da riprovare
  tra 30 min.
- FV 3000 W: col prelievo si spegne la presa a priorità più bassa (3).
- Casa 3500 W: distacco della presa 2 in 2 s, poi la 1 spenta per prelievo.

Prova dello scambio: casa 200 W, presa 1 da 1200 W (priorità 1), presa 3 da 700 W (priorità 3):

- FV 1500 W con la 3 accesa: nessuno scambio (1300 W disponibili, ne servono 1400).
- FV 1650 W: la 3 si spegne ("scambio per Presa 1"), 10 s dopo si accende la 1, misurata 1212 W.
- La stessa prova ha mostrato un errore, ora corretto: la 3, accesa 10 s dopo lo spegnimento della
  1, risultava "non assorbe (−496 W)" perché il riferimento comprendeva ancora la 1. Da allora il
  riferimento usa solo i campioni presi dopo l'ultima commutazione.
