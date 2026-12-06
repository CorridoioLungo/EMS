#pragma once

/*
 * modbus_rtu.h - Master Modbus RTU minimale: lettura input register (0x04) e scrittura di un
 * float su due holding register (0x10), con CRC16. Basta per gli SDM120M.
 */

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Master Modbus RTU minimale sulla RS485 della KC868-A6
esp_err_t modbus_init(void);

// Funzione 0x04: legge `count` input register a partire da `reg`
esp_err_t modbus_read_input(uint8_t slave, uint16_t reg, uint16_t count, uint16_t *out);

// Funzione 0x10: scrive un float32 (2 holding register) a partire da `reg`
esp_err_t modbus_write_float(uint8_t slave, uint16_t reg, float value);

// Converte due registri (big-endian, word alta per prima) in float
float modbus_regs_to_float(const uint16_t *regs);

#ifdef __cplusplus
}
#endif
