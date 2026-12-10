# Cablaggio

[English](../en/WIRING.md)

> ⚠️ Parti in tensione. La linea dal contatore di scambio è a monte del generale di casa e resta in
> tensione anche con il generale aperto. Lavoro per un elettricista abilitato.

## Principio

Nel quadro la linea del fotovoltaico si unisce alla linea della rete, a monte dei carichi di casa.
Un misuratore misura il lato rete **prima** dell'unione, l'altro misura la linea FV.

```
 Contatore di scambio ──► [SDM120M #1 "RETE", ID 1] ──┐
                           L in = lato rete            │
                                                       ├──► generale casa ──► carichi
 Contatore produzione ──► [SDM120M #2 "FV", ID 2] ────┘
                           L in = lato inverter

 RS485:  KC868-A6 A ── SDM#1 A ── SDM#2 A
         KC868-A6 B ── SDM#1 B ── SDM#2 B        (doppino twistato, in cascata)

 Carichi: relè A6 n.1 (NO) ──► bobina contattore K1 ──► carico 1
          relè A6 n.2 (NO) ──► bobina contattore K2 ──► carico 2
          …                                             fino a 6
```

## Misuratori Eastron SDM120M

- **SDM #1 – RETE**: in serie sulla **fase** della linea dal contatore di scambio, **prima** del
  punto in cui si unisce la linea FV. "L in" verso la rete, "L out" verso la casa.
  Risultato: *energia importata* = prelievo dalla rete, *esportata* = immissione.
- **SDM #2 – FV**: in serie sulla **fase** della linea FV, prima del punto di unione. "L in" verso
  l'inverter: la produzione risulta come *energia importata*.
- Neutro: ciascun misuratore ha il suo morsetto N per la misura di tensione e l'alimentazione.
- Corrente massima 45 A, base 5 A, avvio 0,25 A (scheda tecnica SDM120).
- Consumo casa = P_rete + P_FV (calcolato dal firmware). Per comandare le prese basta il
  misuratore di rete; quello del FV serve per la visualizzazione e per il consumo casa.

### Impostazioni Modbus (protocollo SDM120-Modbus RTU)

- Di fabbrica: **2400 baud, 8N1, ID 1**. Velocità ammesse: 1200, 2400, 4800, 9600.
- I due misuratori devono avere **ID diversi**. Il firmware si aspetta RETE = 1 e FV = 2
  (`METER_ID_GRID` / `METER_ID_PV` in `firmware/main/config.h`). Per cambiare l'ID collega solo
  quel misuratore e usa *Cambio ID Modbus* nella pagina web: scrive il registro holding `0x0014`
  (Meter ID, float, 1–247) con la funzione 0x10. Il cambio è immediato.
- Facoltativo: 9600 baud per entrambi (registro holding `0x001C`, valore 2; richiede il riavvio
  del misuratore e la modifica di `RS485_BAUD` in `config.h`).

### Registri letti dal firmware (funzione 0x04, float32 big-endian, 2 registri ciascuno)

| Grandezza | Indirizzo | Unità |
|---|---|---|
| Tensione | 0x0000 | V |
| Corrente | 0x0006 | A |
| Potenza attiva | 0x000C | W |
| Frequenza | 0x0046 | Hz |
| Energia attiva importata | 0x0048 | kWh |
| Energia attiva esportata | 0x004A | kWh |

Il protocollo non documenta il segno della potenza attiva durante l'immissione. Verificalo al primo
collegamento con il FV in produzione: se la potenza RETE resta positiva mentre si immette, imposta
`grid_sign` a −1 nella pagina web (*Verso misuratore rete*). Lo stesso vale per il FV con
`pv_sign`. Il firmware non indovina il verso da solo.

### Alternativa: DAC1100 V2

Il DAC1100 V2 (monofase, 100 A, bidirezionale) è stato provato sulla scheda e funziona al posto
dell'SDM120M. Il firmware lo riconosce da solo (dalla frequenza in `0x0030`) e la pagina web
mostra il modello accanto a "OK".

- Morsetti: L dal contatore (**IN**) sul **2**, L verso casa (**OUT**) sull'**1**, N su 3/4/5;
  RS485 **8 = A**, **7 = B**, 6 = G (non necessario).
- Stesse impostazioni di fabbrica: 2400 baud, 8N1, ID 1. **L'ID si cambia solo dal menu del
  misuratore** (tasto premuto 5 s, password, voce `Id`): la pagina web rifiuta il cambio ID.
- In immissione la potenza è negativa, come serve al firmware.
- Registri (funzione 0x04, float32): tensione, corrente e potenza come l'SDM120M; frequenza
  `0x0030`; energia importata `0x0500`, esportata `0x0502`, totale `0x0504`.

Si possono anche mescolare i due modelli: ogni misuratore viene riconosciuto per conto suo.

## KC868-A6

<img src="../images/oled_variants.png" width="520" alt="Pagine OLED: flussi di giorno, di sera e di notte, pagina dispositivo">

| Funzione | Collegamento | GPIO / indirizzo |
|---|---|---|
| RS485 (MAX13487, direzione automatica) | morsetti A/B | TX = IO27, RX = IO14 (UART2) |
| Relè (PCF8574, attivi bassi) | morsetti relè 1…6 | I2C 0x24 |
| Ingressi digitali (PCF8574) | morsetti DI 1…6 | I2C 0x22 (non usati) |
| OLED SSD1306 128×64 | connettore display | I2C 0x3C |
| RTC DS1307 | sulla scheda | I2C 0x68, storico dei blackout (pila CR1220 facoltativa) |
| Bus I2C | — | SDA = IO4, SCL = IO15, 100 kHz |
| Tasto USER | sulla scheda | IO0 (tenuto 5 s = configurazione WiFi) |
| Alimentazione | 12 V DC | dall'alimentatore DIN |

**Non usare IO12** per nulla che possa tenerlo alto all'accensione: è un pin di strapping e, se è
alto all'avvio, imposta la flash a 1,8 V e la scheda non parte.

## Prese e carichi

- Ogni relè della A6 (1–6) comanda una presa; nome e priorità si impostano dalla pagina web.
- I carichi grossi (boiler, pompe di calore…) passano da un **contattore modulare** 2P 25 A con
  bobina 230 V AC. La bobina è alimentata attraverso il contatto **NO** del relè e protetta dal
  magnetotermico 2 A. I carichi piccoli (qualche centinaio di watt) possono usare direttamente il
  contatto del relè, nei limiti della sua portata.
- Il boiler tiene il suo termostato meccanico in serie alla resistenza: la A6 decide solo *se* può
  scaldare; quando l'acqua è calda il boiler si ferma da solo e la scheda vede la presa come
  "non assorbe".
- Con la A6 spenta o guasta i relè sono aperti e i carichi restano spenti. Se si vuole un
  funzionamento di riserva, aggiungere un selettore (AUTO / 0 / MAN) in parallelo al contatto della A6.
