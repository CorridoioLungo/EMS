#pragma once

/*
 * ui_pages - Schermate a rotazione per l'OLED SSD1306 128x64
 *
 *   A. Flussi di energia: fotovoltaico, rete, casa, con il flusso animato
 *   B. Le 6 prese: quadrati arrotondati col numero, pieni se accese
 *   C. Una pagina per ogni presa abilitata: nome, potenza, stato, da quanto
 *   D. Dispositivo: IP, rete Wi-Fi, da quanto e' acceso, stato generale
 *
 * "In azione": quando il controllore sta per accendere o spegnere una presa,
 * la sta misurando, fa uno scambio o un distacco, la rotazione si ferma e
 * compare la vista di quell'azione (con conto alla rovescia o avanzamento).
 * Dopo una commutazione compare per 3 s la conferma ACCESA / SPENTA.
 *
 * In fondo allo schermo: un puntino per pagina, un trattino su quella attuale.
 * La parte di disegno e' C puro (gira anche sul PC per le anteprime).
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UI_W        128
#define UI_H        64
#define UI_FB_SIZE  (UI_W * UI_H / 8)
#define UI_FRAME_MS 100          /* 10 fotogrammi al secondo */

#define UI_LOADS     6
#define UI_NAME_LEN 20

/* Durata di ogni pagina, in millisecondi */
#define UI_PAGE_FLOW_MS   8000
#define UI_PAGE_LOADS_MS  5000
#define UI_PAGE_LOAD_MS   4000   /* ogni singola presa */
#define UI_PAGE_INFO_MS   5000
#define UI_PAGE_POWER_MS  5000   /* blackout (solo se ce ne sono) */
#define UI_POWER_ROWS     4      /* blackout mostrati sul display */

/* Rete nella pagina A: 1 = immissione mostrata come "+" (guadagno),
   prelievo come "-". 0 = convenzione del firmware (prelievo positivo). */
#define UI_GRID_SHOW_GAIN 1

/* Tempi della misura di una presa: devono coincidere con controller.c */
#define UI_LEARN_SETTLE_S 30     /* LEARN_SETTLE_S */
#define UI_LEARN_SAMPLES  60     /* LEARN_SAMPLES (1 al secondo) */

#define UI_EVENT_MS   3000       /* conferma ACCESA / SPENTA */
#define UI_CANCEL_MS  2000       /* accensione / spegnimento annullati */

enum { UI_MODE_AUTO = 0, UI_MODE_OFF = 1, UI_MODE_ON = 2 };   /* = load_mode_t */
enum { UI_LEARN_IDLE = 0, UI_LEARN_SETTLE = 1, UI_LEARN_MEASURE = 2 }; /* = learn_state_t */

typedef struct {
    char name[UI_NAME_LEN];
    bool enabled, on, probing, idle, learned;
    int  idle_remaining_s;
    int  power_w;            /* potenza appresa */
    int  priority, mode;
    int  since_s;            /* -1 = mai commutata */
    int  last_delta_w;
    int  learn;              /* UI_LEARN_* */
    int  wait_on_s;          /* spenta da meno del minimo: secondi prima di poterla riaccendere */
} ui_load_t;

/* Tutto cio' che le pagine mostrano: lo riempie il task (o l'anteprima sul PC) */
typedef struct {
    float grid_w;            /* > 0 prelievo, < 0 immissione; NAN se assente */
    float pv_w;              /* NAN se assente */
    float house_w;           /* NAN se assente */
    bool  measure_ok, sim;
    ui_load_t load[UI_LOADS];
    bool  wifi_ok;
    char  ip[16];
    char  ssid[33];
    int   rssi;
    bool  mqtt_configured, mqtt_ok;
    const char *svc;         /* nome del servizio mostrato: NULL = "MQTT" (ESPHome: "HA") */

    /* configurazione WiFi (rete della scheda accesa) */
    int   setup;             /* 0 spenta, 1 in attesa, 2 collegamento, 3 collegata */
    char  ap_ssid[33];
    char  ap_pass[17];
    char  ap_ip[16];
    int   ap_clients;
    char  setup_error[48];
    uint32_t uptime_s;

    /* blackout (power_log): dal piu' recente; orari UTC, 0 = sconosciuto */
    int      power_count;                    /* eventi nello storico (0 = pagina nascosta) */
    uint32_t power_start[UI_POWER_ROWS];
    uint32_t power_end[UI_POWER_ROWS];
    int      power_rtc;                      /* power_rtc_t */
    bool     power_time_valid;

    /* stato del controllore (per le viste "in azione") */
    int   on_timer_s, off_timer_s, next_candidate;
    bool  shedding, swapping;
    /* parametri (settings_t) */
    int   on_delay_s, off_delay_s, min_on_s, margin_w, off_import_w, shed_w;
} ui_data_t;

#define UI_HIST 84           /* secondi di consumo nel grafico della misura */

typedef struct {
    int frame;
    int page;                /* indice nella lista corrente */
    int page_frames;         /* fotogrammi trascorsi sulla pagina */
    /* viste "in azione" */
    float hist[UI_HIST];     /* consumo casa, un campione al secondo */
    int   hist_n;
    bool  have_prev, prev_on[UI_LOADS];
    int   event_load, event_frames;  bool event_on;
    int   last_type, last_load, cancel_type, cancel_load, cancel_frames;
    int   action_type, action_frames;   /* per le animazioni d'ingresso */
} ui_pages_t;

void ui_pages_init(ui_pages_t *ui);
/* Disegna il fotogramma successivo e fa avanzare la rotazione. */
void ui_pages_step(ui_pages_t *ui, const ui_data_t *d, uint8_t fb[UI_FB_SIZE]);

#if defined(ESP_PLATFORM) && !defined(EMS_DRAW_ONLY)   /* EMS_DRAW_ONLY: solo il disegno (versione ESPHome) */
/* Avvia il task del display (aspetta la fine dell'animazione di avvio se presente). */
void ui_pages_start(void);
/* Display acceso o spento (pagina web, Home Assistant). La scelta resta salvata; durante la
   configurazione del WiFi il display si accende comunque, perche' mostra la password. */
void ui_display_set(bool on);
bool ui_display_get(void);
#endif

#ifdef __cplusplus
}
#endif
