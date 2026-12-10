#pragma once

/*
 * boot_anim.h - Animazione di accensione: la batteria "EMS" si carica una lettera per volta,
 * ogni lettera è una fase vera dell'avvio (misure, WiFi, MQTT).
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BOOT_ANIM_W        128
#define BOOT_ANIM_H        64
#define BOOT_ANIM_FB_SIZE  (BOOT_ANIM_W * BOOT_ANIM_H / 8)
#define BOOT_ANIM_FRAME_MS 40      /* 25 fotogrammi al secondo */

/* Fasi dell'avvio, una per lettera */
#define BOOT_STAGE_MEASURE 0       /* E: misure pronte            */
#define BOOT_STAGE_WIFI    1       /* M: Wi-Fi connesso (IP)      */
#define BOOT_STAGE_MQTT    2       /* S: servizi / MQTT connesso  */

typedef enum {
    BOOT_STAGE_PENDING = 0,
    BOOT_STAGE_OK,
    BOOT_STAGE_FAIL,
} boot_stage_t;

/* Stato dell'animazione (da trattare come opaco) */
typedef struct {
    int frame;
    int global, global_t;
    int cell, cell_t;
    int cell_phase[3];
    float level[3], level_from;
    bool failed[3], all_ok;
} boot_anim_t;

/*
 * Parte di disegno, C puro (gira anche sul PC per le anteprime).
 * boot_anim_step disegna il fotogramma successivo nel framebuffer (formato
 * pagine SSD1306) in base allo stato delle tre fasi; *invert = true quando lo
 * schermo va invertito. Ritorna false quando l'animazione e' finita.
 */
void boot_anim_init(boot_anim_t *a);
/* Nome della terza fase: "MQTT" (default) o, nella versione ESPHome, "HA". */
void boot_anim_set_service_label(const char *label);
bool boot_anim_step(boot_anim_t *a, const boot_stage_t stage[3],
                    uint8_t fb[BOOT_ANIM_FB_SIZE], bool *invert);

#if defined(ESP_PLATFORM) && !defined(EMS_DRAW_ONLY)   /* EMS_DRAW_ONLY: solo il disegno (versione ESPHome) */
/* Avvia l'animazione in un task separato: il resto dell'avvio prosegue. */
void boot_anim_start(void);
/* Comunica l'esito di una fase (BOOT_STAGE_MEASURE / _WIFI / _MQTT).
   Se una fase resta in attesa oltre 40 s viene mostrata come fallita. */
void boot_anim_set_stage(int index, boot_stage_t result);
/* Blocca finche' l'animazione non e' finita (display gia' pulito). */
void boot_anim_wait(void);
#endif

#ifdef __cplusplus
}
#endif
