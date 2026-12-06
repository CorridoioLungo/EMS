/*
 * EMS controller per Kincony KC868-A6
 * - misura: 2 × Eastron SDM120M su RS485 (rete e fotovoltaico), oppure simulazione
 * - controllo: prese sui relè 1..LOAD_COUNT per priorità, con potenza appresa (controller.c)
 * - interfacce: OLED, pagina web locale, MQTT opzionale
 */

#include <math.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "driver/i2c.h"
#include "boot_anim.h"
#include "boot_stages.h"
#include "config.h"
#include "controller.h"
#include "meter.h"
#include "mqtt_manager.h"
#include "relay.h"
#include "settings.h"
#include "ssd1306.h"
#include "ui_pages.h"
#include "webserver.h"
#include "wifi.h"

static const char *TAG = "ems_controller";

static void i2c_master_init(void)
{
    i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = I2C_MASTER_SDA_IO,
        .scl_io_num = I2C_MASTER_SCL_IO,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master = {.clk_speed = I2C_MASTER_FREQ_HZ},
    };
    ESP_ERROR_CHECK(i2c_param_config(I2C_MASTER_PORT, &conf));
    ESP_ERROR_CHECK(i2c_driver_install(I2C_MASTER_PORT, conf.mode, 0, 0, 0));
}

// Elenca i dispositivi presenti sul bus: utile per verificare gli indirizzi
static void i2c_scan(void)
{
    char found[128] = "";
    size_t len = 0;
    for (uint8_t addr = 0x08; addr < 0x78; addr++) {
        i2c_cmd_handle_t cmd = i2c_cmd_link_create();
        i2c_master_start(cmd);
        i2c_master_write_byte(cmd, (addr << 1) | I2C_MASTER_WRITE, true);
        i2c_master_stop(cmd);
        esp_err_t r = i2c_master_cmd_begin(I2C_MASTER_PORT, cmd, pdMS_TO_TICKS(20));
        i2c_cmd_link_delete(cmd);
        if (r == ESP_OK && len < sizeof(found) - 6) {
            len += snprintf(found + len, sizeof(found) - len, " 0x%02X", addr);
        }
    }
    ESP_LOGI(TAG, "Scan I2C:%s", len ? found : " nessun dispositivo");
}

static void publish_value(const char *name, const char *fmt, float value)
{
    if (isnan(value)) return;
    char topic[96];
    char payload[24];
    snprintf(topic, sizeof(topic), "ems/%s/sensor/%s", DEVICE_ID, name);
    snprintf(payload, sizeof(payload), fmt, value);
    mqtt_manager_publish(topic, payload, true);
}

// Pubblica su MQTT (il display lo gestisce ui_pages)
static void ui_task(void *arg)
{
    uint32_t cycle = 0;
    while (1) {
        meter_data_t m;
        controller_status_t c;
        meter_get(&m);
        controller_get(&c);

        if (mqtt_manager_connected() && (cycle % 5) == 0) {
            if (c.measure_ok) {
                publish_value("grid_power", "%.0f", m.grid_w);
                publish_value("house_power", "%.0f", m.house_w);
                publish_value("voltage", "%.1f", m.voltage);
                publish_value("grid_import_kwh", "%.3f", m.grid_import_kwh);
                publish_value("grid_export_kwh", "%.3f", m.grid_export_kwh);
            }
            if (m.pv_ok) {
                publish_value("pv_power", "%.0f", m.pv_w);
                publish_value("pv_kwh", "%.3f", m.pv_kwh);
            }
            mqtt_manager_publish_relay_states();
        }

        cycle++;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "Avvio EMS controller...");

    settings_init();        // NVS + parametri
    i2c_master_init();
    i2c_scan();

    relay_init();           // per primo: porta tutti i relè a OFF
    ssd1306_init(I2C_MASTER_PORT, I2C_ADDR_OLED);
    boot_anim_start();      // animazione in un task separato, l'avvio prosegue

    meter_start();
    controller_start();

    wifi_init_sta(WIFI_SSID, WIFI_PASS);
    mqtt_manager_init(MQTT_BROKER_URI);
    webserver_start();
    boot_stages_start();    // segue misure / Wi-Fi / MQTT e accende le lettere

    xTaskCreate(ui_task, "ui", 4096, NULL, 3, NULL);
    ui_pages_start();       // schermate a rotazione sul display
}
