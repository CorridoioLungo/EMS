#pragma once

/*
 * meter.h - Lettura dei due Eastron SDM120M (rete e fotovoltaico) su Modbus RTU, oppure
 * valori simulati per le prove al banco. I dati restano in memoria e si leggono
 * con meter_get() da qualunque task.
 */

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "config.h"

#ifdef __cplusplus
extern "C" {
#endif

// Convenzione: grid_w > 0 prelievo dalla rete, grid_w < 0 immissione.
//              pv_w >= 0 produzione. house_w = grid_w + pv_w = consumo casa.
typedef struct {
    bool sim;            // valori simulati
    bool grid_ok;        // misuratore RETE letto nell'ultimo ciclo
    bool pv_ok;          // misuratore FV letto nell'ultimo ciclo
    float grid_w;
    float pv_w;
    float house_w;       // NAN se manca il FV
    float voltage;
    float grid_a;
    float pv_a;
    float frequency;
    float grid_import_kwh;
    float grid_export_kwh;
    float pv_kwh;
    int64_t grid_updated_us;   // istante dell'ultima lettura valida della rete
    uint32_t errors;           // letture Modbus fallite (contatore)
} meter_data_t;

// Parametri della simulazione (non persistenti)
typedef struct {
    int pv_w;                          // produzione FV simulata
    int house_w;                       // consumo casa simulato, prese escluse
    int load_w[LOAD_COUNT];            // potenza reale dei carichi simulati (0 = presa vuota)
    bool load_idle[LOAD_COUNT];        // carico che non assorbe (spento, in temperatura)
} meter_sim_t;

esp_err_t meter_start(void);
void meter_get(meter_data_t *out);
void meter_sim_get(meter_sim_t *out);
void meter_sim_set(const meter_sim_t *in);

// Cambia l'ID Modbus di un SDM120M (registro holding 0x0014).
// Da usare con un solo misuratore collegato al bus.
esp_err_t meter_change_id(uint8_t from, uint8_t to);

#ifdef __cplusplus
}
#endif
