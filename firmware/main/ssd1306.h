#pragma once

/*
 * ssd1306.h - Driver minimale del display OLED SSD1306 128x64 su I2C (inizializzazione e
 * testo a righe). Il disegno a pixel usa ssd1306_fb.c.
 */

#include "esp_err.h"
#include "driver/i2c.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t ssd1306_init(i2c_port_t i2c_num, uint8_t addr);
esp_err_t ssd1306_clear(void);
esp_err_t ssd1306_display_text(uint8_t page, const char* text);

#ifdef __cplusplus
}
#endif