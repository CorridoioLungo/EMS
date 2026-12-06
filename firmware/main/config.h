#pragma once

/*
 * config.h - Configurazione hardware della Kincony KC868-A6: pin I2C e RS485, indirizzi dei
 * chip, numero di relè/prese, ID Modbus dei misuratori. Le credenziali (WiFi di
 * riserva, MQTT) stanno in secrets.h, che non va mai pubblicato.
 */

#include "driver/i2c.h"
#include "driver/uart.h"

// ---------------------------------------------------------------------------
// Credenziali: stanno in main/secrets.h (ignorato da git).
// Copia main/secrets.example.h in main/secrets.h e inserisci i tuoi valori.
// ---------------------------------------------------------------------------
#if __has_include("secrets.h")
#include "secrets.h"
#else
#pragma message("main/secrets.h non trovato: uso credenziali segnaposto (vedi secrets.example.h)")
#define WIFI_SSID "YOUR_SSID"
#define WIFI_PASS "YOUR_PASSWORD"
#define MQTT_BROKER_URI ""
#define MQTT_USERNAME ""
#define MQTT_PASSWORD ""
#endif

#define DEVICE_ID "kc868_a6_001"
#define DEVICE_NAME "EMS KC868-A6"

// ---------------------------------------------------------------------------
// Bus I2C della KC868-A6 (vedi docs/it/CABLAGGIO.md)
// ---------------------------------------------------------------------------
#define I2C_MASTER_PORT    I2C_NUM_0
#define I2C_MASTER_SDA_IO  4
#define I2C_MASTER_SCL_IO  15
#define I2C_MASTER_FREQ_HZ 100000   // il PCF8574 supporta al massimo 100 kHz

#define I2C_ADDR_RELAY_PCF 0x24     // PCF8574 uscite relè
#define I2C_ADDR_OLED      0x3C     // GME12864-42 (SSD1306)
#define OLED_COL_OFFSET    0        // 0 = SSD1306, 2 = SH1106

// ---------------------------------------------------------------------------
// Relè: la scheda ne ha 6 (PCF8574 -> 74HCT14 -> ULN2003, attivi a livello BASSO)
// Ogni relè comanda una presa (direttamente o tramite contattore).
// ---------------------------------------------------------------------------
#define RELAY_COUNT  6
#define LOAD_COUNT   6   // prese gestite: relè 1..LOAD_COUNT

// ---------------------------------------------------------------------------
// RS485 della KC868-A6 (MAX13487, direzione automatica) -> 2 × Eastron SDM120M
// Default di fabbrica SDM120M: 2400 baud, 8N1, ID 1 (vedi docs/it/CABLAGGIO.md)
// ---------------------------------------------------------------------------
#define RS485_UART      UART_NUM_2
#define RS485_TX_IO     27
#define RS485_RX_IO     14
#define RS485_BAUD      2400

#define METER_ID_GRID   1   // SDM120M sulla linea del contatore di scambio
#define METER_ID_PV     2   // SDM120M sulla linea del fotovoltaico

// Limite del contratto (usato come riferimento nella pagina web)
#define CONTRACT_LIMIT_W 3000
