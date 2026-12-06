/*
 * relay.c - Relè: tiene in memoria lo stato delle 6 uscite e scrive il byte intero sul
 * PCF8574 a ogni modifica. Il bus I2C è condiviso con il display: accesso con mutex.
 */

#include "relay.h"
#include "config.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "RELAY";

// Sulla KC868-A6 i pin del PCF8574 pilotano i relè tramite 74HCT14 (invertente)
// e ULN2003: pin BASSO = relè ECCITATO. All'accensione il PCF8574 ha tutti
// i pin ALTI, quindi tutti i relè partono spenti.
static uint8_t port_out = 0xFF;
static SemaphoreHandle_t lock;

static esp_err_t pcf8574_write(uint8_t value)
{
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (I2C_ADDR_RELAY_PCF << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, value, true);
    i2c_master_stop(cmd);
    esp_err_t r = i2c_master_cmd_begin(I2C_MASTER_PORT, cmd, pdMS_TO_TICKS(100));
    i2c_cmd_link_delete(cmd);
    return r;
}

esp_err_t relay_init(void)
{
    lock = xSemaphoreCreateMutex();
    port_out = 0xFF;
    esp_err_t r = pcf8574_write(port_out);
    if (r != ESP_OK) {
        ESP_LOGE(TAG, "PCF8574 relè non risponde a 0x%02X: %s", I2C_ADDR_RELAY_PCF, esp_err_to_name(r));
    } else {
        ESP_LOGI(TAG, "PCF8574 relè a 0x%02X, %d relè tutti OFF", I2C_ADDR_RELAY_PCF, RELAY_COUNT);
    }
    return r;
}

esp_err_t relay_set(uint8_t id, bool on)
{
    if (id < 1 || id > RELAY_COUNT) return ESP_ERR_INVALID_ARG;
    uint8_t bit = (uint8_t)(1u << (id - 1));

    xSemaphoreTake(lock, portMAX_DELAY);
    uint8_t next = on ? (port_out & ~bit) : (port_out | bit);
    esp_err_t r = pcf8574_write(next);
    if (r == ESP_OK) port_out = next;
    xSemaphoreGive(lock);

    if (r == ESP_OK) {
        ESP_LOGI(TAG, "Relè %d -> %s", id, on ? "ON" : "OFF");
    } else {
        ESP_LOGE(TAG, "Relè %d: scrittura PCF8574 fallita: %s", id, esp_err_to_name(r));
    }
    return r;
}

bool relay_get(uint8_t id)
{
    if (id < 1 || id > RELAY_COUNT) return false;
    return (port_out & (1u << (id - 1))) == 0;
}
