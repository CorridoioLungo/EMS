# Distinta componenti

[English](../en/BOM.md) · [CSV](../BOM.csv)

Prezzi indicativi (2026, Italia), variano molto da un negozio all'altro.

| # | Componente | Q.tà | Scelta | Note | Prezzo |
|---|---|---|---|---|---|
| 1 | Controller | 1 | Kincony KC868-A6 | ESP32-WROOM-32 4 MB, 6 relè, RS485, connettore OLED, alimentazione 12 V | vedi negozio |
| 2 | Display OLED | 1 | 0,96" SSD1306 128×64 I2C (indirizzo 0x3C) | spesso venduto con la A6; un SH1106 funziona impostando `OLED_COL_OFFSET` a 2 | 3–8 € |
| 3 | Misuratore di energia | 2 | **Eastron SDM120M** (SDM120-Modbus) | 1 modulo DIN, inserzione diretta 0,25–5(45) A, Modbus RTU su RS485, energia importata/esportata separata. Uno per la **rete** (ID Modbus 1), uno per il **FV** (ID 2). La versione MID non serve (misura non fiscale) | 35–55 € cad. |
| 4 | Contattore modulare | 1 per carico grosso | 2P, 25 A AC-1, bobina 230 V AC (es. ABB ESB25-20N-06, Finder 22.32.0.230.4340, Hager ESC225) | bobina comandata dal contatto NO di un relè della A6 | 20–40 € cad. |
| 5 | Alimentatore 12 V DIN | 1 | Mean Well HDR-15-12 (12 V, 1,25 A) o equivalente | alimenta la A6 dentro il quadro | 12–20 € |
| 6 | Magnetotermico | 1 | 1P+N 2 A curva C | protegge l'alimentatore della A6 e i circuiti voltmetrici degli SDM120M | 10–20 € |
| 7 | Magnetotermici dei carichi | 1 per carico | 1P+N 10–16 A curva C | di solito già presenti: verificare | — |
| 8 | Cavo RS485 | qualche m | doppino twistato schermato (es. LiYCY 2×2×0,5, o Cat5/6) | A/B ai due SDM120M e alla A6 | 1–2 €/m |
| 9 | Resistenza di terminazione | 1–2 | 120 Ω ¼ W | solo se il bus supera qualche metro | < 1 € |
| 10 | Varie | — | capicorda, morsetti, etichette, eventuale SPD | | 10–30 € |

**Totale indicativo** con due contattori, scheda esclusa: circa 130–220 €.

## Perché l'Eastron SDM120M

- Misura la **potenza attiva** e tiene separate energia prelevata e immessa: è ciò che serve per
  capire se c'è surplus e per restare sotto il limite del contatore.
- Ha il suo display nel quadro, quindi le letture si vedono anche con la A6 spenta.
- Parla Modbus RTU: due fili verso la porta RS485 della A6, niente da calibrare.

Una prima versione misurava con pinze amperometriche SCT-013, un modulo di tensione ZMPT101B e un
ADC ADS1115. Dava solo la potenza apparente e non distingueva prelievo e immissione, quindi è stata
abbandonata.

## Perché i contattori

I relè della A6 sono piccoli relè da circuito stampato. Un boiler da 1,5 kW o più, acceso e spento
più volte al giorno, vuole un contattore modulare adatto (AC-1, 25 A). Il relè comanda solo la
bobina.
