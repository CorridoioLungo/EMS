/*
 * ssd1306_fb.c - Invio di un framebuffer 128x64 al display mandando solo le colonne cambiate
 * (il bus è a 100 kHz per via del PCF8574: lo schermo intero costa ~95 ms).
 */

#include "ssd1306_fb.h"
#include "config.h"
#include "driver/i2c.h"
#include "freertos/FreeRTOS.h"
#include <string.h>

#define FB_W    128
#define FB_PAGES 8
#define MERGE_GAP 6   /* colonne uguali sotto cui conviene unire due tratti */

static uint8_t shadow[FB_W * FB_PAGES];   /* cio' che c'e' ora sul display */
static bool full_redraw;                  /* shadow non affidabile: invia tutto */

static esp_err_t write(uint8_t control, const uint8_t *buf, size_t len)
{
    i2c_cmd_handle_t h = i2c_cmd_link_create();
    i2c_master_start(h);
    i2c_master_write_byte(h, (I2C_ADDR_OLED << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(h, control, true);   /* 0x00 comandi, 0x40 dati */
    i2c_master_write(h, buf, len, true);
    i2c_master_stop(h);
    esp_err_t r = i2c_master_cmd_begin(I2C_MASTER_PORT, h, pdMS_TO_TICKS(100));
    i2c_cmd_link_delete(h);
    return r;
}

static esp_err_t write_run(int page, int x0, int x1, const uint8_t *data)
{
    int col = x0 + OLED_COL_OFFSET;
    const uint8_t pos[] = {
        (uint8_t)(0xB0 | page),
        (uint8_t)(0x00 | (col & 0x0F)),
        (uint8_t)(0x10 | (col >> 4)),
    };
    esp_err_t r = write(0x00, pos, sizeof(pos));
    if (r != ESP_OK) return r;
    return write(0x40, data + x0, x1 - x0 + 1);
}

void ssd1306_fb_reset(void)
{
    memset(shadow, 0, sizeof(shadow));
    full_redraw = false;
}

void ssd1306_fb_invalidate(void)
{
    full_redraw = true;
}

esp_err_t ssd1306_fb_flush(const uint8_t fb[1024])
{
    if (full_redraw) {
        for (int page = 0; page < FB_PAGES; page++) {
            esp_err_t r = write_run(page, 0, FB_W - 1, fb + page * FB_W);
            if (r != ESP_OK) return r;
        }
        memcpy(shadow, fb, sizeof(shadow));
        full_redraw = false;
        return ESP_OK;
    }
    for (int page = 0; page < FB_PAGES; page++) {
        const uint8_t *row = fb + page * FB_W;
        uint8_t *old = shadow + page * FB_W;
        int x = 0;
        while (x < FB_W) {
            if (row[x] == old[x]) { x++; continue; }
            /* inizio di un tratto cambiato: estendilo finche' le differenze
               sono separate da meno di MERGE_GAP colonne uguali */
            int start = x, end = x, same = 0;
            for (x++; x < FB_W; x++) {
                if (row[x] != old[x]) { end = x; same = 0; }
                else if (++same >= MERGE_GAP) break;
            }
            esp_err_t r = write_run(page, start, end, row);
            if (r != ESP_OK) return r;
            memcpy(old + start, row + start, end - start + 1);
        }
    }
    return ESP_OK;
}

esp_err_t ssd1306_fb_power(bool on)
{
    const uint8_t cmd = on ? 0xAF : 0xAE;
    return write(0x00, &cmd, 1);
}

esp_err_t ssd1306_fb_invert(bool on)
{
    const uint8_t cmd = on ? 0xA7 : 0xA6;
    return write(0x00, &cmd, 1);
}
