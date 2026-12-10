#pragma once

/*
 * controller.h - Interfaccia del controllo prese: stato di ogni presa, eventi recenti e
 * comandi (dimentica la potenza misurata). La logica è descritta in controller.c.
 */

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "config.h"
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    LEARN_IDLE = 0,
    LEARN_SETTLE,    // attesa dopo l'accensione
    LEARN_MEASURE,   // raccolta campioni
} learn_state_t;

typedef struct {
    char name[LOAD_NAME_LEN];
    bool enabled;
    uint8_t priority;
    uint8_t mode;          // load_mode_t
    bool on;               // relè chiuso
    bool idle;             // ultima prova: non assorbiva (vuota, spenta o in temperatura)
    int idle_remaining_s;  // secondi prima di riprovarla
    int power_w;           // potenza misurata (0 se mai misurata)
    bool learned;
    bool probing;          // accesa per misurarne la potenza
    learn_state_t learn;
    int since_s;           // da quanto è nello stato attuale (-1 mai commutata)
    int last_delta_w;      // ultima variazione misurata all'accensione
    int wait_on_s;         // spenta da meno di min_off_s: secondi prima che possa riaccendersi (0 = pronta)
} load_status_t;

#define CONTROLLER_LOG_LEN 12

typedef struct {
    load_status_t load[LOAD_COUNT];
    bool measure_ok;        // misura di rete valida
    bool shedding;          // distacco per superamento limite in corso
    bool swapping;          // scambio di prese in corso
    int on_timer_s;         // da quanto il surplus basta per la prossima presa
    int off_timer_s;        // da quanto si preleva oltre soglia
    int next_candidate;     // indice della prossima presa da accendere, -1 nessuna
    char status[48];        // stato sintetico per display e web
    int log_count;
    struct {
        int64_t t_s;        // secondi dall'avvio
        char msg[64];
    } log[CONTROLLER_LOG_LEN];   // eventi, il più recente per primo
} controller_status_t;

esp_err_t controller_start(void);
void controller_get(controller_status_t *out);

// Dimentica la potenza misurata di una presa: verrà provata di nuovo
void controller_forget_load(int index);

#ifdef __cplusplus
}
#endif
