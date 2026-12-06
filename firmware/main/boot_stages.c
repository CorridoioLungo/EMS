/*
 * boot_stages.c - Collega l'animazione di accensione alle fasi reali del firmware.
 *
 * Un task controlla ogni 100 ms:
 *   E (misure) : OK alla prima lettura valida del misuratore RETE, o se e' attiva
 *                la simulazione; FAIL dopo BOOT_TIMEOUT_MEASURE_MS
 *   M (Wi-Fi)  : OK quando la scheda ha un indirizzo IP; FAIL dopo BOOT_TIMEOUT_WIFI_MS
 *   S (MQTT)   : OK quando il client MQTT e' connesso al broker, oppure subito se
 *                MQTT non e' configurato (MQTT_BROKER_URI vuoto); FAIL se il Wi-Fi
 *                e' fallito o dopo BOOT_TIMEOUT_MQTT_MS dalla connessione Wi-Fi
 *
 * Non modifica nulla: legge solo funzioni gia' pubbliche (meter_get,
 * mqtt_manager_connected) e l'interfaccia di rete standard di ESP-IDF.
 * Va avviato dopo wifi_init_sta().
 */

#include "boot_stages.h"
#include "boot_anim.h"
#include "config.h"
#include "meter.h"
#include "mqtt_manager.h"
#include "wifi.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BOOT_TIMEOUT_MEASURE_MS 10000
#define BOOT_TIMEOUT_WIFI_MS    30000
#define BOOT_TIMEOUT_MQTT_MS    10000

static const char *TAG = "boot_stages";

static bool wifi_has_ip(void)
{
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip;
    return netif && esp_netif_get_ip_info(netif, &ip) == ESP_OK && ip.ip.addr != 0;
}

static void boot_stages_task(void *arg)
{
    (void)arg;
    const int64_t t0 = esp_timer_get_time() / 1000;
    int64_t wifi_ok_at = -1;
    boot_stage_t s[3] = { BOOT_STAGE_PENDING, BOOT_STAGE_PENDING, BOOT_STAGE_PENDING };
    const bool mqtt_configured = MQTT_BROKER_URI[0] != '\0';

    while (s[0] == BOOT_STAGE_PENDING || s[1] == BOOT_STAGE_PENDING || s[2] == BOOT_STAGE_PENDING) {
        const int64_t now = esp_timer_get_time() / 1000 - t0;

        if (s[0] == BOOT_STAGE_PENDING) {
            meter_data_t m;
            meter_get(&m);
            if (m.sim || m.grid_updated_us > 0)        s[0] = BOOT_STAGE_OK;
            else if (now > BOOT_TIMEOUT_MEASURE_MS)    s[0] = BOOT_STAGE_FAIL;
        }

        if (s[1] == BOOT_STAGE_PENDING) {
            wifi_setup_info_t w;
            wifi_get_setup_info(&w);
            if (wifi_has_ip())                         { s[1] = BOOT_STAGE_OK; wifi_ok_at = now; }
            else if (!w.has_credentials)               s[1] = BOOT_STAGE_FAIL;   /* va configurato */
            else if (now > BOOT_TIMEOUT_WIFI_MS)       s[1] = BOOT_STAGE_FAIL;
        }

        if (s[2] == BOOT_STAGE_PENDING) {
            if (s[1] == BOOT_STAGE_FAIL)               s[2] = BOOT_STAGE_FAIL;
            else if (!mqtt_configured)                 s[2] = BOOT_STAGE_OK;
            else if (mqtt_manager_connected())         s[2] = BOOT_STAGE_OK;
            else if (wifi_ok_at >= 0 && now - wifi_ok_at > BOOT_TIMEOUT_MQTT_MS)
                                                       s[2] = BOOT_STAGE_FAIL;
        }

        for (int i = 0; i < 3; i++) boot_anim_set_stage(i, s[i]);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    ESP_LOGI(TAG, "Avvio: misure %s, Wi-Fi %s, MQTT %s",
             s[0] == BOOT_STAGE_OK ? "OK" : "NO",
             s[1] == BOOT_STAGE_OK ? "OK" : "NO",
             s[2] == BOOT_STAGE_OK ? (mqtt_configured ? "OK" : "non configurato") : "NO");
    vTaskDelete(NULL);
}

void boot_stages_start(void)
{
    xTaskCreate(boot_stages_task, "boot_stages", 3072, NULL, 3, NULL);
}
