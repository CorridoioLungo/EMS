#pragma once

/*
 * power_log - Storico dei blackout: a che ora e' mancata la corrente e a che ora e' tornata.
 *
 * Come funziona
 *  - Ora giusta: appena c'e' internet la scheda prende l'ora (SNTP) e la scrive nel DS1307.
 *    All'accensione, se il DS1307 sta ancora contando (pila presente), l'ora e' subito valida.
 *  - Battito: finche' l'ora e' valida la scheda annota "sono viva alle ..."
 *      * nella RAM del DS1307 ogni 10 s (non consuma la flash; serve la pila)
 *      * in NVS ogni 60 s, finche' non e' dimostrato che la pila funziona
 *        (usura trascurabile: con 24 KB di NVS una pagina si cancella ~2 volte al giorno)
 *  - All'avvio, se il motivo e' "accensione" o "calo di tensione", e' stato un blackout:
 *      inizio = ultimo battito (errore massimo 10 s o 60 s)
 *      fine   = ora dell'avvio (subito con la pila, oppure appena arriva l'ora da internet:
 *               ora attuale - tempo trascorso dall'avvio)
 *    I riavvii software (aggiornamento, crash, tasto USER) non sono blackout.
 *  - Lo storico (ultimi POWER_LOG_MAX eventi) sta in NVS, namespace "pwrlog".
 *
 * Tutti gli orari sono secondi dal 1970 in UTC (0 = sconosciuto); l'ora locale si
 * ottiene con localtime_r(): il fuso e' impostato da power_log_init() (POWER_LOG_TZ).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef POWER_LOG_TZ
#define POWER_LOG_TZ "CET-1CEST,M3.5.0,M10.5.0/3"   /* Italia, con ora legale */
#endif
#define POWER_LOG_MAX        20
#define POWER_LOG_HB_RTC_S   10       /* battito nella RAM del DS1307 */
#define POWER_LOG_HB_NVS_S   60       /* battito in NVS (senza pila) */
#define POWER_LOG_VALID_EPOCH 1704067200u   /* 2024-01-01: prima di cosi' l'ora non e' valida */

/* flag di un evento */
#define POWER_EV_START_UNKNOWN 0x01   /* nessun battito valido: inizio sconosciuto */
#define POWER_EV_END_UNKNOWN   0x02   /* in attesa dell'ora da internet (o mai arrivata) */
#define POWER_EV_BROWNOUT      0x04   /* riavvio per calo di tensione, non spegnimento netto */
#define POWER_EV_START_COARSE  0x08   /* inizio dal battito NVS: errore fino a 60 s (altrimenti 10 s) */

typedef struct {
    uint32_t start;   /* ultimo battito prima del blackout (UTC), 0 = sconosciuto */
    uint32_t end;     /* avvio dopo il blackout (UTC), 0 = sconosciuto */
    uint16_t flags;
    uint16_t reserved;
} power_event_t;

typedef enum {
    POWER_RTC_ABSENT = 0,  /* DS1307 non risponde */
    POWER_RTC_STOPPED,     /* fermo: pila assente/scarica o mai impostato */
    POWER_RTC_RUNNING,     /* conta, ma la pila non e' ancora stata messa alla prova */
    POWER_RTC_BATTERY_OK,  /* ha superato un blackout: la pila funziona */
} power_rtc_t;

typedef struct {
    power_rtc_t rtc;
    bool time_valid;       /* l'ora di sistema e' affidabile */
    bool synced;           /* ora presa da internet da questo avvio */
    int  reset_reason;     /* esp_reset_reason() di questo avvio */
    int  count;            /* eventi nello storico */
} power_log_status_t;

/* ---- logica pura (testata sul PC) ---------------------------------------------- */

/*
 * Decide se all'avvio c'e' un blackout da registrare.
 *   power_reset: avvio per accensione o calo di tensione
 *   first_boot : primo avvio in assoluto con questo modulo (niente da confrontare)
 *   last_hb    : ultimo battito valido (0 = nessuno), hb_coarse: viene dalla NVS
 *   boot_epoch : ora dell'avvio, 0 se non ancora nota
 * Ritorna true e riempie *ev se c'e' un evento.
 */
bool power_log_boot_event(bool power_reset, bool brownout, bool first_boot,
                          uint32_t last_hb, bool hb_coarse, uint32_t boot_epoch,
                          power_event_t *ev);

/* Completa un evento in attesa quando l'ora diventa nota. */
void power_log_resolve_end(power_event_t *ev, uint32_t boot_epoch);

/* Durata in secondi, -1 se sconosciuta. */
long power_log_duration(const power_event_t *ev);

/* Testo breve per display: "07/12 01:04" (ora locale), "--/-- --:--" se sconosciuto. */
void power_log_fmt_time(uint32_t epoch, char *out, size_t n);
/* "45s", "12m", "2h10m", "3g04h" (en: "3d04h"); "?" se sconosciuta. */
void power_log_fmt_duration(long s, char *out, size_t n, bool english);

/* Battito nella RAM del DS1307: 7 byte con firma e CRC. */
#define POWER_LOG_HB_LEN 7
void     power_log_hb_encode(uint32_t epoch, uint8_t out[POWER_LOG_HB_LEN]);
uint32_t power_log_hb_decode(const uint8_t in[POWER_LOG_HB_LEN]);   /* 0 se non valido */

#if defined(ESP_PLATFORM) && !defined(EMS_DRAW_ONLY)   /* EMS_DRAW_ONLY: solo il disegno (versione ESPHome) */
/* Subito dopo settings_init() e i2c_master_init(): fuso orario, ora dal DS1307,
   riconoscimento del blackout appena finito. */
void power_log_init(void);
/* Dopo wifi_init_sta(): ora da internet (SNTP) e task del battito. */
void power_log_start(void);

void power_log_get_status(power_log_status_t *out);
/* Copia gli eventi, dal piu' recente. Ritorna quanti. */
int  power_log_get(power_event_t *out, int max);
/* Cancella lo storico (dalla pagina web). */
void power_log_clear(void);

/* JSON pronti per web e MQTT (ritornano la lunghezza scritta) */
/* {"count":3,"start":"2026-12-07T00:04:10+00:00","end":"...","duration_s":7800,
    "start_approx_s":10,"rtc":"battery_ok","time_valid":true}   (campi null se sconosciuti) */
int power_log_json_last(char *out, size_t size);
/* {"rtc":"...","time_valid":true,"synced":true,"events":[{"start":1765065850,"end":...,
    "duration_s":...,"flags":0},...]}   (epoch UTC, null se sconosciuti; per la pagina web) */
int power_log_json_list(char *out, size_t size);
#endif

#ifdef __cplusplus
}
#endif
