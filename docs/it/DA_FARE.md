# Da fare

[English](../en/TODO.md)

Cosa manca per chiudere il progetto, aggiornato al 10 dicembre 2026. La prova sul campo dirà il resto:
molte cose si capiranno solo con l'impianto vero.

## Prova sul campo

- [ ] Seguire [PROVA_SUL_CAMPO.md](PROVA_SUL_CAMPO.md): prima le misure, poi una presa, poi tutte.
- [ ] Collegare il secondo DAC1100 (fotovoltaico) e dargli l'ID Modbus 2 dal suo menu.
- [ ] Controllare i segni di rete e FV, il consumo casa e il distacco oltre 2900 W.
- [ ] Ritocchi di visualizzazione emersi dalla prova (display, pagina web, plancia).

## Firmware ESP-IDF (MQTT)

- [ ] Ricaricarlo sulla scheda (ora c'è ESPHome) e provare le ultime modifiche:
  - nuovi entity_id delle prese in Home Assistant (`…ems_kc868_a6_presa_N_…`), rimuovendo prima il
    dispositivo ESPHome;
  - "MQTT" sull'animazione di avvio e sulla pagina Dispositivo;
  - stato "spenta, pronta tra N min", sensore *pronta tra* e pagina web.
- [ ] Provare la versione in inglese.
- [ ] Passare al nuovo driver I2C di ESP-IDF (ora compila con l'avviso del driver vecchio).

## Versione ESPHome

- [ ] Provare la versione in inglese sulla scheda.
- [ ] Facoltativo: storico dei blackout (DS1307; il driver I2C vecchio va in conflitto con quello di
  ESPHome), simulazione, cambio ID Modbus dalla pagina web.
- [ ] Compilazione da un percorso con spazi: oggi va copiata in una cartella senza spazi
  ([ESPHOME.md](ESPHOME.md)).

## Home Assistant

- [ ] Plancia *Prese*: controllare il pulsante Acceso grigio con la clessidra durante il minimo spento.
- [ ] Configurare la plancia Energia (rete, immissione, fotovoltaico).

## Batteria

- [ ] Sceglierla e comprarla (marca, protocollo: Modbus, rete o solo integrazione di Home Assistant).
- [ ] Collegarla: oggi la versione ESPHome legge SOC e potenza da due sensori di Home Assistant;
  se serve, lettura diretta Modbus e supporto anche nel firmware ESP-IDF.
- [ ] Provare la logica "prima la batteria" (soglia SOC 95%, isteresi 5%).
