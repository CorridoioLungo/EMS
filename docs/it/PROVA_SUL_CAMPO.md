# Prova sul campo

[English](../en/FIELD_TEST.md)

Cosa fare quando la scheda passa dal banco all'impianto vero. L'idea è andare per gradi: prima
le misure, poi una presa sola, poi tutte, registrando tutto per poterlo controllare dopo.

> ⚠️ I lavori nel quadro li fa un elettricista abilitato (vedi [INSTALLAZIONE.md](INSTALLAZIONE.md)).

## Prima di andare nel quadro

- [ ] Firmware aggiornato e scheda collegata al WiFi di casa; indirizzo annotato.
- [ ] Simulazione **spenta**, parametri di default (*Ripristina default*).
- [ ] Tutte le prese **non usate** (in *Configura prese* nessuna spunta).
- [ ] Il registratore funziona dal PC (sezione sotto).

## Giorno 1 – solo misure, nessuna presa

1. Montare e cablare i due SDM120M come in [CABLAGGIO.md](CABLAGGIO.md).
2. Con un solo misuratore sul bus: *Cambio ID Modbus* da 1 a 2 sul misuratore FV. Poi collegare
   anche quello di rete.
3. Controlli (dalla pagina web):
   - [ ] *Rete (ID 1): OK · FV (ID 2): OK*, valori uguali ai display dei misuratori;
   - [ ] con il sole e pochi consumi **Rete negativa** (immissione, verde); se no `grid_sign` = −1;
   - [ ] **Fotovoltaico positivo** quando produce; se no `pv_sign` = −1;
   - [ ] **Consumo casa** plausibile; accendendo un carico noto (bollitore, phon) sale della sua
     potenza.
4. Avviare il registratore e lasciarlo andare almeno un giorno intero.

## Giorni 2–3 – una presa

1. Collegare il carico più importante (es. il boiler) tramite il suo contattore.
2. Abilitarla in *Configura prese*, priorità 1, modalità AUTO.
3. Controlli:
   - [ ] con surplus la scheda la **prova** e ne misura la potenza (evento "assorbe … W"), che
     corrisponde a quella del carico;
   - [ ] quando l'acqua è calda risulta "non assorbe" e viene riprovata dopo 30 min;
   - [ ] con una nuvola o la sera si spegne (evento "prelievo …");
   - [ ] nessun battere del contattore: tra un'accensione e l'altra almeno 5 min.

## Giorni 4–7 – tutte le prese

Aggiungere le altre prese una alla volta, con le priorità volute. Controlli:

- [ ] accensione in ordine di priorità, una presa alla volta;
- [ ] **scambio**: quando una presa importante ci sta solo spegnendone di meno importanti;
- [ ] **distacco**: accendendo a mano carichi grossi (forno, phon, lavatrice in riscaldamento) oltre il
  limite, la scheda stacca entro 2 s e il contatore **non** scatta;
- [ ] **misura interrotta**: se durante una misura passa una nuvola, la presa si spegne senza
  aspettare la fine.

## Alla fine della settimana

- [ ] Confrontare energia immessa (misuratore RETE) e prodotta (misuratore FV) con i contatori
  ufficiali: pochi punti percentuali di differenza sono normali.
- [ ] Contare quanta energia è finita nelle prese invece che in rete (dal CSV: periodi con prese
  accese e rete vicina a zero).
- [ ] Regolare i parametri se serve:
  - accensioni e spegnimenti troppo frequenti → aumentare *Margine accensione* o i ritardi;
  - si immette ancora molto con prese spente → diminuire il margine;
  - prelievi lunghi prima dello spegnimento → diminuire *Ritardo spegnimento*.
- [ ] Annotare cosa non torna e aprire una segnalazione su GitHub.

## Il registratore

[`tools/field_log.py`](../../tools/field_log.py) legge la scheda ogni 5 s dalla rete di casa e
salva tutto in CSV. Serve solo Python, nessuna libreria aggiuntiva. Il PC deve restare acceso.

```powershell
python tools\field_log.py 192.168.1.57
```

- `field_log/ems_AAAA-MM-GG.csv`: una riga ogni 5 s con rete, FV, casa, tensione, energie, errori
  Modbus, stato del controllo e, per ogni presa, accesa/stato/potenza misurata.
- `field_log/events.csv`: gli eventi del controllo (accensioni, misure, spegnimenti, distacchi).
- Opzioni: `-i 10` legge ogni 10 s, `-o cartella` cambia la cartella. Se la scheda non risponde il
  programma aspetta e riprova; se la scheda si riavvia lo scrive.

I file CSV si aprono con Excel o LibreOffice (separatore: virgola). Con Home Assistant le stesse
informazioni finiranno nel suo storico e il registratore non servirà più.
