#pragma once

/*
 * Estensione del driver ssd1306.c, senza modificarlo: invio di un framebuffer
 * intero 128x64, mandando sul bus I2C solo le colonne cambiate rispetto al
 * fotogramma precedente (il bus va a 100 kHz: uno schermo intero costa ~100 ms,
 * una cella dell'animazione ~15 ms).
 */

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Da chiamare dopo ssd1306_init()/ssd1306_clear(): considera lo schermo nero. */
void      ssd1306_fb_reset(void);
/* Dimentica cio' che c'e' sul display: il prossimo flush invia tutto lo schermo
   (dopo un errore I2C o se qualcun altro ha scritto sul display). */
void      ssd1306_fb_invalidate(void);
/* Invia fb[1024] (fb[pagina*128 + x], bit y%8) mandando solo le differenze. */
esp_err_t ssd1306_fb_flush(const uint8_t fb[1024]);
/* Inversione hardware di tutto lo schermo (comandi 0xA7 / 0xA6). */
esp_err_t ssd1306_fb_invert(bool on);
/* Pannello acceso / spento (comandi 0xAF / 0xAE): da spento la RAM resta, non consuma. */
esp_err_t ssd1306_fb_power(bool on);

#ifdef __cplusplus
}
#endif
