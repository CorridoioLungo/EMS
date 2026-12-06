/*
 * settings.c - Salvataggio dei parametri in NVS (un blob con versione). Valori di default
 * nella funzione defaults(); se la struttura cambia si ripartisce dai default.
 */

#include "settings.h"
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "SETTINGS";
#define NVS_NS   "ems"
#define NVS_KEY  "settings"
#define SETTINGS_VERSION 3   // v3: 6 prese con nome, priorità e potenza misurata

typedef struct {
    uint16_t version;
    settings_t s;
} settings_blob_t;

static settings_t current;
static SemaphoreHandle_t lock;

static void default_params(settings_t *s)
{
    s->margin_w = 200;
    s->on_delay_s = 60;
    s->off_import_w = 100;
    s->off_delay_s = 30;
    s->min_on_s = 300;
    s->min_off_s = 300;
    s->shed_w = 2900;
    s->idle_retry_s = 1800;
    s->probe_min_w = 200;
    s->grid_sign = 1;
    s->pv_sign = 1;
    s->sim_enabled = false;
}

static void defaults(settings_t *s)
{
    memset(s, 0, sizeof(*s));
    default_params(s);
    for (int i = 0; i < LOAD_COUNT; i++) {
        snprintf(s->load[i].name, LOAD_NAME_LEN, "Presa %d", i + 1);
        s->load[i].enabled = 0;
        s->load[i].priority = i + 1;
        s->load[i].mode = LOAD_MODE_AUTO;
        s->load[i].learned = 0;
        s->load[i].power_w = 0;
    }
}

static esp_err_t save(const settings_t *s)
{
    settings_blob_t blob = { .version = SETTINGS_VERSION, .s = *s };
    nvs_handle_t h;
    esp_err_t r = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (r != ESP_OK) return r;
    r = nvs_set_blob(h, NVS_KEY, &blob, sizeof(blob));
    if (r == ESP_OK) r = nvs_commit(h);
    nvs_close(h);
    if (r != ESP_OK) ESP_LOGE(TAG, "Salvataggio fallito: %s", esp_err_to_name(r));
    return r;
}

esp_err_t settings_init(void)
{
    lock = xSemaphoreCreateMutex();

    esp_err_t r = nvs_flash_init();
    if (r == ESP_ERR_NVS_NO_FREE_PAGES || r == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        r = nvs_flash_init();
    }
    ESP_ERROR_CHECK(r);

    defaults(&current);
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        settings_blob_t blob;
        size_t len = sizeof(blob);
        r = nvs_get_blob(h, NVS_KEY, &blob, &len);
        nvs_close(h);
        if (r == ESP_OK && len == sizeof(blob) && blob.version == SETTINGS_VERSION) {
            current = blob.s;
            ESP_LOGI(TAG, "Parametri caricati da NVS");
            return ESP_OK;
        }
    }
    ESP_LOGI(TAG, "Parametri di default");
    return save(&current);
}

void settings_get(settings_t *out)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    *out = current;
    xSemaphoreGive(lock);
}

esp_err_t settings_set(const settings_t *in)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    bool changed = memcmp(&current, in, sizeof(current)) != 0;
    current = *in;
    xSemaphoreGive(lock);
    return changed ? save(in) : ESP_OK;
}

esp_err_t settings_reset(void)
{
    settings_t s;
    settings_get(&s);
    bool sim = s.sim_enabled;
    default_params(&s);   // le prese (nomi, priorità, potenze) restano
    // la simulazione è una modalità, non un parametro: si esce solo da /api/sim,
    // che azzera anche le potenze misurate in simulazione
    s.sim_enabled = sim;
    return settings_set(&s);
}

esp_err_t settings_forget_all_power(void)
{
    settings_t s;
    settings_get(&s);
    for (int i = 0; i < LOAD_COUNT; i++) {
        s.load[i].learned = 0;
        s.load[i].power_w = 0;
    }
    return settings_set(&s);
}
