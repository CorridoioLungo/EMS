/*
 * meter.c - Misure: un task legge di continuo i due misuratori (potenza, corrente, tensione,
 * frequenza, energie) e applica il verso impostato (grid_sign / pv_sign).
 * Modello riconosciuto dalla frequenza: SDM120M in 0x0046, DAC1100 V2 in 0x0030.
 * In simulazione calcola la rete da FV, casa e prese accese, senza toccare il bus.
 */

#include "meter.h"
#include <math.h>
#include <string.h>
#include "modbus_rtu.h"
#include "relay.h"
#include "settings.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "METER";

// Registri SDM120 (funzione 0x04, float32): vedi docs/it/CABLAGGIO.md
#define REG_BLOCK_START   0x0000   // 0x0000 tensione, 0x0006 corrente, 0x000C potenza attiva
#define REG_BLOCK_COUNT   14
#define REG_FREQUENCY     0x0046
#define REG_IMPORT_KWH    0x0048   // 0x0048 importata, 0x004A esportata
#define REG_METER_ID      0x0014   // holding
// DAC1100 V2: tensione, corrente e potenza come l'SDM120; il resto altrove
#define DAC_REG_FREQUENCY 0x0030
#define DAC_REG_IMPORT    0x0500   // 0x0500 importata, 0x0502 esportata, 0x0504 totale

#define POLL_PERIOD_MS    1000
#define ENERGY_EVERY_N    10       // energie e frequenza ogni 10 cicli

static SemaphoreHandle_t lock;
static meter_data_t data;
static meter_sim_t sim = {
    .pv_w = 2500,
    .house_w = 400,
    .load_w = { 1500, 1100, 600, 0, 0, 0 },
};

typedef struct {
    float voltage, current, power;
} sdm_basic_t;

static esp_err_t sdm_read_basic(uint8_t id, sdm_basic_t *out)
{
    uint16_t regs[REG_BLOCK_COUNT];
    esp_err_t r = modbus_read_input(id, REG_BLOCK_START, REG_BLOCK_COUNT, regs);
    if (r != ESP_OK) return r;
    out->voltage = modbus_regs_to_float(&regs[0x00]);
    out->current = modbus_regs_to_float(&regs[0x06]);
    out->power = modbus_regs_to_float(&regs[0x0C]);
    return ESP_OK;
}

const char *meter_model_name(meter_model_t m)
{
    return m == METER_MODEL_SDM120 ? "SDM120M" : m == METER_MODEL_DAC1100 ? "DAC1100" : "";
}

static bool read_freq(uint8_t id, uint16_t reg, float *f)
{
    uint16_t r[2];
    if (modbus_read_input(id, reg, 2, r) != ESP_OK) return false;
    *f = modbus_regs_to_float(r);
    return *f > 40.0f && *f < 70.0f;
}

// Riconosce il modello da dove sta la frequenza (l'SDM120 non ha 0x0030, il DAC1100 ha 0 in 0x0046)
static meter_model_t detect_model(uint8_t id)
{
    float f;
    meter_model_t m = read_freq(id, REG_FREQUENCY, &f) ? METER_MODEL_SDM120
                    : read_freq(id, DAC_REG_FREQUENCY, &f) ? METER_MODEL_DAC1100 : METER_MODEL_UNKNOWN;
    if (m != METER_MODEL_UNKNOWN) ESP_LOGI(TAG, "Misuratore ID %d: %s", id, meter_model_name(m));
    return m;
}

static esp_err_t sdm_read_energy(uint8_t id, meter_model_t model, float *import_kwh, float *export_kwh)
{
    uint16_t regs[4];
    esp_err_t r = modbus_read_input(id, model == METER_MODEL_DAC1100 ? DAC_REG_IMPORT : REG_IMPORT_KWH, 4, regs);
    if (r != ESP_OK) return r;
    *import_kwh = modbus_regs_to_float(&regs[0]);
    *export_kwh = modbus_regs_to_float(&regs[2]);
    return ESP_OK;
}

static float noise(float amplitude)
{
    return ((float)(esp_random() % 2001) / 1000.0f - 1.0f) * amplitude;
}

static void poll_sim(meter_data_t *d)
{
    meter_sim_t s;
    xSemaphoreTake(lock, portMAX_DELAY);
    s = sim;
    xSemaphoreGive(lock);

    float loads = 0;
    for (int i = 0; i < LOAD_COUNT; i++) {
        if (relay_get(i + 1) && !s.load_idle[i]) loads += s.load_w[i];
    }
    float pv = s.pv_w > 0 ? s.pv_w + noise(20) : 0;
    float house = s.house_w + loads + noise(30);
    d->sim = true;
    d->grid_ok = d->pv_ok = true;
    d->pv_w = pv;
    d->house_w = house;
    d->grid_w = house - pv;
    d->voltage = 230.0f + noise(2);
    d->frequency = 50.0f;
    d->grid_a = fabsf(d->grid_w) / d->voltage;
    d->pv_a = pv / d->voltage;
    d->grid_updated_us = esp_timer_get_time();
}

static void poll_real(meter_data_t *d, bool energy, int grid_sign, int pv_sign)
{
    sdm_basic_t g, p;
    d->sim = false;

    d->grid_ok = sdm_read_basic(METER_ID_GRID, &g) == ESP_OK;
    if (!d->grid_ok) d->grid_model = METER_MODEL_UNKNOWN;   // si riconosce di nuovo quando torna
    else if (d->grid_model == METER_MODEL_UNKNOWN) d->grid_model = detect_model(METER_ID_GRID);
    if (d->grid_ok) {
        d->grid_w = grid_sign * g.power;
        d->grid_a = g.current;
        d->voltage = g.voltage;
        d->grid_updated_us = esp_timer_get_time();
    } else {
        d->errors++;
    }

    d->pv_ok = sdm_read_basic(METER_ID_PV, &p) == ESP_OK;
    if (!d->pv_ok) d->pv_model = METER_MODEL_UNKNOWN;
    else if (d->pv_model == METER_MODEL_UNKNOWN) d->pv_model = detect_model(METER_ID_PV);
    if (d->pv_ok) {
        d->pv_w = pv_sign * p.power;
        d->pv_a = p.current;
        if (!d->grid_ok) d->voltage = p.voltage;
    } else {
        d->errors++;
    }

    d->house_w = (d->grid_ok && d->pv_ok) ? d->grid_w + d->pv_w : NAN;

    if (energy) {
        float imp, exp;
        if (d->grid_ok && sdm_read_energy(METER_ID_GRID, d->grid_model, &imp, &exp) == ESP_OK) {
            // se il verso è invertito, importata ed esportata si scambiano
            d->grid_import_kwh = grid_sign > 0 ? imp : exp;
            d->grid_export_kwh = grid_sign > 0 ? exp : imp;
        }
        if (d->pv_ok && sdm_read_energy(METER_ID_PV, d->pv_model, &imp, &exp) == ESP_OK) {
            d->pv_kwh = pv_sign > 0 ? imp : exp;
        }
        uint16_t f[2];
        uint8_t id = d->grid_ok ? METER_ID_GRID : METER_ID_PV;
        meter_model_t model = d->grid_ok ? d->grid_model : d->pv_model;
        uint16_t freg = model == METER_MODEL_DAC1100 ? DAC_REG_FREQUENCY : REG_FREQUENCY;
        if ((d->grid_ok || d->pv_ok) && modbus_read_input(id, freg, 2, f) == ESP_OK) {
            d->frequency = modbus_regs_to_float(f);
        }
    }
}

static void meter_task(void *arg)
{
    uint32_t cycle = 0;
    bool last_grid_ok = true, last_pv_ok = true, last_sim = false;
    while (1) {
        settings_t s;
        settings_get(&s);

        meter_data_t d;
        xSemaphoreTake(lock, portMAX_DELAY);
        d = data;
        xSemaphoreGive(lock);

        if (s.sim_enabled) {
            poll_sim(&d);
        } else {
            poll_real(&d, (cycle % ENERGY_EVERY_N) == 0, s.grid_sign, s.pv_sign);
            if (d.grid_ok != last_grid_ok || last_sim) {
                ESP_LOGI(TAG, "Misuratore RETE (ID %d): %s", METER_ID_GRID, d.grid_ok ? "OK" : "non risponde");
            }
            if (d.pv_ok != last_pv_ok || last_sim) {
                ESP_LOGI(TAG, "Misuratore FV (ID %d): %s", METER_ID_PV, d.pv_ok ? "OK" : "non risponde");
            }
            last_grid_ok = d.grid_ok;
            last_pv_ok = d.pv_ok;
        }
        if (s.sim_enabled != last_sim) {
            ESP_LOGW(TAG, "Simulazione %s", s.sim_enabled ? "ATTIVA" : "disattivata");
        }
        last_sim = s.sim_enabled;

        xSemaphoreTake(lock, portMAX_DELAY);
        data = d;
        xSemaphoreGive(lock);

        cycle++;
        vTaskDelay(pdMS_TO_TICKS(POLL_PERIOD_MS));
    }
}

esp_err_t meter_start(void)
{
    lock = xSemaphoreCreateMutex();
    memset(&data, 0, sizeof(data));
    data.house_w = NAN;
    modbus_init();
    xTaskCreate(meter_task, "meter", 4096, NULL, 6, NULL);
    return ESP_OK;
}

void meter_get(meter_data_t *out)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    *out = data;
    xSemaphoreGive(lock);
}

void meter_sim_get(meter_sim_t *out)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    *out = sim;
    xSemaphoreGive(lock);
}

void meter_sim_set(const meter_sim_t *in)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    sim = *in;
    xSemaphoreGive(lock);
}

esp_err_t meter_change_id(uint8_t from, uint8_t to)
{
    if (to < 1 || to > 247) return ESP_ERR_INVALID_ARG;
    // il DAC1100 ha altri registri di configurazione: scrivere 0x0014 non e' sicuro
    if (detect_model(from) == METER_MODEL_DAC1100) {
        ESP_LOGW(TAG, "Cambio ID %d -> %d rifiutato: DAC1100, usare il menu del misuratore", from, to);
        return ESP_ERR_NOT_SUPPORTED;
    }
    esp_err_t r = modbus_write_float(from, REG_METER_ID, (float)to);
    ESP_LOGW(TAG, "Cambio ID SDM120M %d -> %d: %s", from, to, esp_err_to_name(r));
    return r;
}
