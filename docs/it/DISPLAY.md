# Il display OLED

[English](../en/DISPLAY.md)

La KC868-A6 ha un OLED SSD1306 128×64. Il firmware ci disegna un'animazione di accensione, pagine a
rotazione, le viste delle azioni in corso e le schermate di configurazione WiFi. Tutte le immagini
qui sono disegnate sul PC dallo stesso codice C che gira sulla scheda
([tools/oled_preview](../../tools/oled_preview)), quindi sono pixel per pixel ciò che mostra il
display.

## Animazione di accensione

<img src="../images/oled_boot.gif" width="420" alt="Animazione di accensione, tutto OK">
<img src="../images/oled_boot_no_wifi.gif" width="420" alt="Animazione di accensione con WiFi e MQTT falliti">

Le tre lettere della batteria sono le tre fasi **reali** dell'avvio:

| Lettera | Fase | Riuscita quando | Fallita quando |
|---|---|---|---|
| **E** | misure | prima lettura valida del misuratore RETE, oppure simulazione attiva | nessuna lettura entro 10 s |
| **M** | WiFi | la scheda ha un indirizzo IP | nessun IP entro 30 s, o nessuna rete di casa configurata |
| **S** | servizi / MQTT | client connesso al broker, oppure subito se MQTT non è configurato | WiFi fallito, o nessuna connessione entro 10 s dall'IP |

Cosa si vede:
1. La batteria si disegna dal centro; compaiono le lettere "spente", a puntini.
2. Una cella alla volta, E → M → S:
   - **in attesa**: il liquido sale lentamente fino a ~70% e ondeggia, sotto compare la fase
     (`WIFI...`);
   - **riuscita**: la cella si riempie, la lettera appare in negativo, la cella lampeggia (`WIFI OK`);
   - **fallita**: il liquido si svuota, la lettera lampeggia e resta spenta (`WIFI NO`).
3. Fine: se tutto è OK doppio lampo dello schermo e `ENERGY MANAGER`; altrimenti resta l'elenco di
   cosa manca (es. `NO WIFI MQTT`) per ~3 s.

Circa 7 s con un avvio normale; con errori dipende dai timeout. L'animazione gira in un task suo: il
resto dell'avvio (e il controllo delle prese) prosegue nel frattempo.

<img src="../images/oled_boot_keyframes.png" width="260" alt="Fotogrammi chiave dell'animazione">
<img src="../images/oled_boot_anim.gif" width="420" alt="Solo l'animazione">

## Pagine a rotazione

<img src="../images/oled_pages.gif" width="520" alt="Pagine a rotazione">

Le pagine si alternano da sole. In fondo allo schermo c'è un puntino per ogni pagina e un trattino
sulla pagina attuale.

| Pagina | Contenuto | Durata |
|---|---|---|
| **Flussi** | Icone fotovoltaico, rete e casa in cerchi, collegate da linee. Una linea tratteggiata è ferma; una linea piena con "pacchetti" che scorrono indica il verso del flusso. Sotto ogni icona la potenza arrotondata al centinaio di W. L'anello è doppio quando il nodo partecipa a un flusso. `SIM` in alto a sinistra se la simulazione è attiva. L'immissione è mostrata con il `+` (guadagno), il prelievo con il `-` (`UI_GRID_SHOW_GAIN` in `ui_pages.h`) | 8 s |
| **Prese** | 6 quadrati arrotondati con il numero. Pieno = accesa (sotto la potenza misurata). Vuoto = spenta (`OFF`), oppure `NA` se non assorbe. Lampeggiante = `PROVA` (sta misurando). Bordo a puntini = presa non usata | 5 s |
| **Presa n** | Una pagina per ogni presa usata: nome, potenza appresa, pastiglia ON/OFF/PROVA/NA, da quanto è accesa o spenta, priorità e modalità, ultima variazione misurata (o "Riprovo tra…" se non assorbe, "Pronta tra…" finché non è passato il minimo spento) | 4 s ciascuna |
| **BLACKOUT** | solo se c'è almeno un blackout: gli ultimi 4 ("07/12 01:04  2h10m": inizio e durata; "?? fino …" se l'inizio è sconosciuto) e in fondo lo stato dell'orologio | 5 s |
| **Dispositivo** | IP, rete WiFi e segnale, da quanto è acceso, stato di misure e MQTT, e in fondo "Tutto OK" o "Controlla: …" | 5 s |

<img src="../images/oled_variants.png" width="520" alt="Flussi con immissione, con prelievo serale, di notte; pagina dispositivo senza WiFi">

## Azioni in corso

<img src="../images/oled_actions.gif" width="520" alt="Viste delle azioni in corso">

Quando il controllo sta per fare qualcosa, la rotazione si mette in pausa e compare la vista di
quell'azione. Quando l'azione finisce, la rotazione riprende dalla pagina in cui era rimasta.

| Vista | Quando | Cosa mostra |
|---|---|---|
| **ACCENDO / PROVO UNA PRESA** | il surplus basta per una presa e corre il ritardo di accensione | riquadro della presa con bordo tratteggiato che gira, conto alla rovescia grande, surplus attuale, potenza che serve (potenza appresa + margine) oppure "Mai misurata", barra di avanzamento |
| **SPENGO** | prelievo oltre soglia, corre il ritardo di spegnimento | riquadro lampeggiante della presa che verrà spenta, conto alla rovescia, prelievo e soglia, barra |
| **MISURO LA PRESA** | una presa è in misura | "Si assesta Ns" per 30 s, poi "Campioni n/60", grafico del consumo che scorre, barra sui 90 s |
| **SCAMBIO PRESE** | scambio di priorità in corso | la presa più importante che sta per entrare, barra indeterminata |
| **DISTACCO!** | prelievo oltre il limite | intestazione lampeggiante, triangolo di pericolo, prelievo e limite |
| **ACCESA / SPENTA** | una presa ha appena cambiato stato | conferma per 3 s, con il riquadro che si apre dal centro |
| **… ANNULLATA/O** | il conto alla rovescia sparisce senza commutazione | per 2 s: "il surplus non basta più" / "il prelievo è rientrato" |

Se ci sono più azioni insieme, l'ordine di importanza è: distacco, conferma, misura, scambio,
spegnimento, accensione.

<img src="../images/oled_actions.png" width="520" alt="Un fotogramma per ogni vista">

## Configurazione WiFi

<img src="../images/oled_setup.png" width="640" alt="Schermate di configurazione">

Mentre la rete della scheda è accesa, questa vista sostituisce la rotazione (solo il distacco è più
importante):
1. **CONFIGURA IL WIFI**: nome della rete della scheda, la sua password e l'indirizzo `192.168.4.1`;
2. **Telefono collegato**: "scegli la rete dal telefono";
3. **WIFI OK**: la rete di casa e l'indirizzo da aprire, es. `http://192.168.1.57`.

## Occupazione del bus I2C

Il bus I2C va a 100 kHz per via del PCF8574 dei relè, che sta sullo stesso bus. Uno schermo intero
costa circa 95 ms, quindi `ssd1306_fb.c` invia solo le colonne cambiate: durante l'animazione di
accensione il fotogramma peggiore costa ~31 ms e la media ~5 ms, durante una pagina circa 10 ms. Lo
schermo intero si ridisegna solo al cambio pagina. I relè trovano sempre il bus libero in tempo.
