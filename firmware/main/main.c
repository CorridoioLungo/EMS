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
#include "power_log.h"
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

// MQTT / Home Assistant: una pubblicazione al secondo (il display lo gestisce ui_pages)
static void mqtt_task(void *arg)
{
    while (1) {
        mqtt_manager_tick();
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
    power_log_init();       // ora dal DS1307, riconosce il blackout appena finito
    ssd1306_init(I2C_MASTER_PORT, I2C_ADDR_OLED);
    boot_anim_start();      // animazione in un task separato, l'avvio prosegue

    meter_start();
    controller_start();

    wifi_init_sta(WIFI_SSID, WIFI_PASS);
    power_log_start();      // ora da internet (SNTP) e battito
    mqtt_manager_init(MQTT_BROKER_URI, MQTT_USERNAME, MQTT_PASSWORD);
    webserver_start();
    boot_stages_start();    // segue misure / Wi-Fi / MQTT e accende le lettere

    xTaskCreate(mqtt_task, "mqtt_pub", 6144, NULL, 3, NULL);
    ui_pages_start();       // schermate a rotazione sul display
}
