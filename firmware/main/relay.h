#pragma once

/*
 * relay.h - Uscite relè della KC868-A6 (PCF8574 su I2C, attive a livello basso).
 */

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Relè della KC868-A6 tramite PCF8574 su I2C. id = 1..RELAY_COUNT
esp_err_t relay_init(void);
esp_err_t relay_set(uint8_t id, bool on);
bool relay_get(uint8_t id);

#ifdef __cplusplus
}
#endif
