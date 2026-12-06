#pragma once

/*
 * settings.h - Parametri persistenti in NVS: soglie e tempi del controllo, verso dei
 * misuratori, configurazione delle 6 prese (nome, priorità, modalità, potenza appresa).
 */

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "config.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    LOAD_MODE_AUTO = 0,   // gestita dalla logica sul surplus
    LOAD_MODE_OFF  = 1,   // sempre spenta
    LOAD_MODE_ON   = 2,   // sempre accesa (salvo distacco per superamento limite)
} load_mode_t;

#define LOAD_NAME_LEN 20

// Configurazione di una presa (relè 1..LOAD_COUNT)
typedef struct {
    char name[LOAD_NAME_LEN];
    uint8_t enabled;      // presa usata (c'è qualcosa collegato)
    uint8_t priority;     // 1 = più importante
    uint8_t mode;         // load_mode_t
    uint8_t learned;      // 1 se la potenza è stata misurata
    int power_w;          // potenza misurata
} load_cfg_t;

// Parametri persistenti (NVS). Potenze in W, tempi in secondi.
typedef struct {
    int margin_w;        // surplus richiesto oltre la potenza della presa per accenderla
    int on_delay_s;      // per quanto deve durare il surplus prima di accendere
    int off_import_w;    // prelievo dalla rete oltre il quale si spegne una presa
    int off_delay_s;     // per quanto deve durare il prelievo prima di spegnere
    int min_on_s;        // tempo minimo di accensione
    int min_off_s;       // tempo minimo di spegnimento
    int shed_w;          // prelievo oltre il quale si stacca subito (limite contatore)
    int idle_retry_s;    // attesa prima di riprovare una presa che non assorbiva
    int probe_min_w;     // surplus minimo per provare una presa mai misurata
    int grid_sign;       // +1 o -1: corregge il verso del misuratore RETE
    int pv_sign;         // +1 o -1: corregge il verso del misuratore FV
    bool sim_enabled;    // misure simulate (prove al banco)
    load_cfg_t load[LOAD_COUNT];
} settings_t;

esp_err_t settings_init(void);            // inizializza NVS e carica i parametri
void settings_get(settings_t *out);
esp_err_t settings_set(const settings_t *in);   // salva in NVS (solo se cambiato)
esp_err_t settings_reset(void);           // parametri di default, prese invariate

// Dimentica la potenza misurata di tutte le prese (es. uscendo dalla simulazione)
esp_err_t settings_forget_all_power(void);

// Tabella dei parametri modificabili (pagina web e Home Assistant usano la stessa)
typedef struct {
    const char *key;      // nome nell'API e nei topic MQTT, es. "margin_w"
    const char *name;     // nome mostrato
    const char *unit;     // "W", "s" o ""
    int min, max;         // valori ammessi
    bool sign;            // true: ammessi solo 1 e -1 (verso dei misuratori)
} settings_param_t;

extern const settings_param_t settings_params[];
extern const int settings_param_count;

int settings_param_get(const settings_t *s, int index);
// Imposta il parametro se il valore è ammesso; false se rifiutato
bool settings_param_set(settings_t *s, int index, int value);
// Indice del parametro con quel nome, -1 se non esiste
int settings_param_find(const char *key);

#ifdef __cplusplus
}
#endif
