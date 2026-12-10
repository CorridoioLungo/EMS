/*
 * boot_anim.c - Animazione di accensione "EMS" a batteria per OLED SSD1306 128x64
 *
 * Ogni lettera e' una fase reale dell'avvio:
 *   E = misure pronte     M = Wi-Fi connesso     S = servizi (MQTT) attivi
 *
 * La batteria si disegna dal centro e compaiono le lettere "spente" a puntini.
 * Poi, una cella alla volta:
 *   - in attesa: il liquido sale lentamente fino a ~70% e ondeggia; sotto la
 *     batteria compare la fase in corso ("WIFI...")
 *   - fase riuscita: la cella si riempie del tutto, la lettera appare in
 *     negativo e la cella lampeggia
 *   - fase fallita: il liquido si svuota, la lettera lampeggia e resta spenta
 * Fine: se tutto e' andato bene doppio lampo e "ENERGY MANAGER"; altrimenti
 * l'elenco di cio' che manca (es. "NO WIFI MQTT").
 *
 * Il disegno e' C puro, senza ESP-IDF: lo stesso codice gira sul PC per le
 * anteprime GIF (preview/). La parte FreeRTOS e' compilata solo con ESP_PLATFORM.
 */

#include "boot_anim.h"
#include "lang.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Geometria                                                          */
/* ------------------------------------------------------------------ */
#define BODY_X0   6      /* corpo batteria: x 6..115, y 4..47          */
#define BODY_X1   115
#define BODY_Y0   4
#define BODY_Y1   47
#define BORDER    2
#define NUB_X0    116    /* polo positivo                              */
#define NUB_X1    119
#define NUB_Y0    18
#define NUB_Y1    33
#define CELL_W    32     /* tre celle 32x36 separate da 3 px           */
#define CELL_H    36
#define CELL_GAP  3
#define CELL_X0   10
#define CELL_Y0   8
#define GLYPH_W   20
#define GLYPH_H   26
#define GLYPH_DX  ((CELL_W - GLYPH_W) / 2)
#define GLYPH_DY  ((CELL_H - GLYPH_H) / 2)
#define TEXT_Y    55     /* riga di testo sotto la batteria            */

/* ------------------------------------------------------------------ */
/* Tempi (fotogrammi da BOOT_ANIM_FRAME_MS)                            */
/* ------------------------------------------------------------------ */
#define N_OUTLINE   10   /* contorno che si allarga                    */
#define T_GHOST     12   /* compaiono le lettere a puntini             */
#define T_CELLS     16   /* parte la prima cella                       */
#define N_MIN_WAIT  8    /* attesa minima per cella, anche se gia' pronta */
#define N_FILL      12   /* completamento del riempimento              */
#define N_FLASH     5    /* lampo della cella carica                   */
#define N_DRAIN     8    /* svuotamento in caso di errore              */
#define N_FAILBLINK 24   /* lettera che lampeggia in caso di errore    */
#define N_MAX_WAIT  (40000 / BOOT_ANIM_FRAME_MS)  /* sicurezza: 40 s = errore */
#define N_ALLFLASH  8
#define N_HOLD_OK   30
#define N_HOLD_FAIL 75   /* con errori il messaggio resta di piu'       */

/* ------------------------------------------------------------------ */
/* Lettere 20x26, bit 19 = colonna di sinistra                        */
/* ------------------------------------------------------------------ */
static const uint32_t glyph[3][GLYPH_H] = {
    { // E
        0xFFFFF, // ####################
        0xFFFFF, // ####################
        0xFFFFF, // ####################
        0xFFFFF, // ####################
        0xF0000, // ####................
        0xF0000, // ####................
        0xF0000, // ####................
        0xF0000, // ####................
        0xF0000, // ####................
        0xF0000, // ####................
        0xF0000, // ####................
        0xFFFF0, // ################....
        0xFFFF0, // ################....
        0xFFFF0, // ################....
        0xFFFF0, // ################....
        0xF0000, // ####................
        0xF0000, // ####................
        0xF0000, // ####................
        0xF0000, // ####................
        0xF0000, // ####................
        0xF0000, // ####................
        0xF0000, // ####................
        0xFFFFF, // ####################
        0xFFFFF, // ####################
        0xFFFFF, // ####################
        0xFFFFF, // ####################
    },
    { // M
        0xFE07F, // #######......#######
        0xFE07F, // #######......#######
        0xFE07F, // #######......#######
        0xF70EF, // ####.###....###.####
        0xF70EF, // ####.###....###.####
        0xF39CF, // ####..###..###..####
        0xF39CF, // ####..###..###..####
        0xF39CF, // ####..###..###..####
        0xF1F8F, // ####...######...####
        0xF1F8F, // ####...######...####
        0xF0F0F, // ####....####....####
        0xF0F0F, // ####....####....####
        0xF060F, // ####.....##.....####
        0xF060F, // ####.....##.....####
        0xF000F, // ####............####
        0xF000F, // ####............####
        0xF000F, // ####............####
        0xF000F, // ####............####
        0xF000F, // ####............####
        0xF000F, // ####............####
        0xF000F, // ####............####
        0xF000F, // ####............####
        0xF000F, // ####............####
        0xF000F, // ####............####
        0xF000F, // ####............####
        0xF000F, // ####............####
    },
    { // S
        0x3FFFF, // ..##################
        0xFFFFF, // ####################
        0xFFFFF, // ####################
        0xFFFFF, // ####################
        0xF0000, // ####................
        0xF0000, // ####................
        0xF0000, // ####................
        0xF0000, // ####................
        0xF0000, // ####................
        0xF0000, // ####................
        0xF0000, // ####................
        0xFFFFE, // ###################.
        0xFFFFF, // ####################
        0xFFFFF, // ####################
        0x7FFFF, // .###################
        0x0000F, // ................####
        0x0000F, // ................####
        0x0000F, // ................####
        0x0000F, // ................####
        0x0000F, // ................####
        0x0000F, // ................####
        0x0000F, // ................####
        0xFFFFF, // ####################
        0xFFFFF, // ####################
        0xFFFFE, // ###################.
        0xFFFFC, // ##################..
    },
};

/* Font 5x7 (stesso di ssd1306.c), caratteri da ' ' a 'Z' */
static const uint8_t font5x7[][5] = {
    {0x00,0x00,0x00,0x00,0x00}, /* ' ' */
    {0x00,0x00,0x5F,0x00,0x00}, /* ! */
    {0x00,0x07,0x00,0x07,0x00}, /* " */
    {0x14,0x7F,0x14,0x7F,0x14}, /* # */
    {0x24,0x2A,0x7F,0x2A,0x12}, /* $ */
    {0x23,0x13,0x08,0x64,0x62}, /* % */
    {0x36,0x49,0x55,0x22,0x50}, /* & */
    {0x00,0x05,0x03,0x00,0x00}, /* ' */
    {0x00,0x1C,0x22,0x41,0x00}, /* ( */
    {0x00,0x41,0x22,0x1C,0x00}, /* ) */
    {0x08,0x2A,0x1C,0x2A,0x08}, /* * */
    {0x08,0x08,0x3E,0x08,0x08}, /* + */
    {0x00,0x50,0x30,0x00,0x00}, /* , */
    {0x08,0x08,0x08,0x08,0x08}, /* - */
    {0x00,0x60,0x60,0x00,0x00}, /* . */
    {0x20,0x10,0x08,0x04,0x02}, /* / */
    {0x3E,0x51,0x49,0x45,0x3E}, /* 0 */
    {0x00,0x42,0x7F,0x40,0x00}, /* 1 */
    {0x42,0x61,0x51,0x49,0x46}, /* 2 */
    {0x21,0x41,0x45,0x4B,0x31}, /* 3 */
    {0x18,0x14,0x12,0x7F,0x10}, /* 4 */
    {0x27,0x45,0x45,0x45,0x39}, /* 5 */
    {0x3C,0x4A,0x49,0x49,0x30}, /* 6 */
    {0x01,0x71,0x09,0x05,0x03}, /* 7 */
    {0x36,0x49,0x49,0x49,0x36}, /* 8 */
    {0x06,0x49,0x49,0x29,0x1E}, /* 9 */
    {0x00,0x36,0x36,0x00,0x00}, /* : */
    {0x00,0x56,0x36,0x00,0x00}, /* ; */
    {0x08,0x14,0x22,0x41,0x00}, /* < */
    {0x14,0x14,0x14,0x14,0x14}, /* = */
    {0x00,0x41,0x22,0x14,0x08}, /* > */
    {0x02,0x01,0x51,0x09,0x06}, /* ? */
    {0x32,0x49,0x79,0x41,0x3E}, /* @ */
    {0x7E,0x11,0x11,0x11,0x7E}, /* A */
    {0x7F,0x49,0x49,0x49,0x36}, /* B */
    {0x3E,0x41,0x41,0x41,0x22}, /* C */
    {0x7F,0x41,0x41,0x22,0x1C}, /* D */
    {0x7F,0x49,0x49,0x49,0x41}, /* E */
    {0x7F,0x09,0x09,0x01,0x01}, /* F */
    {0x3E,0x41,0x41,0x51,0x32}, /* G */
    {0x7F,0x08,0x08,0x08,0x7F}, /* H */
    {0x00,0x41,0x7F,0x41,0x00}, /* I */
    {0x20,0x40,0x41,0x3F,0x01}, /* J */
    {0x7F,0x08,0x14,0x22,0x41}, /* K */
    {0x7F,0x40,0x40,0x40,0x40}, /* L */
    {0x7F,0x02,0x04,0x02,0x7F}, /* M */
    {0x7F,0x04,0x08,0x10,0x7F}, /* N */
    {0x3E,0x41,0x41,0x41,0x3E}, /* O */
    {0x7F,0x09,0x09,0x09,0x06}, /* P */
    {0x3E,0x41,0x51,0x21,0x5E}, /* Q */
    {0x7F,0x09,0x19,0x29,0x46}, /* R */
    {0x46,0x49,0x49,0x49,0x31}, /* S */
    {0x01,0x01,0x7F,0x01,0x01}, /* T */
    {0x3F,0x40,0x40,0x40,0x3F}, /* U */
    {0x1F,0x20,0x40,0x20,0x1F}, /* V */
    {0x7F,0x20,0x18,0x20,0x7F}, /* W */
    {0x63,0x14,0x08,0x14,0x63}, /* X */
    {0x03,0x04,0x78,0x04,0x03}, /* Y */
    {0x61,0x51,0x49,0x45,0x43}, /* Z */
};

static const char *stage_label[3] = { TR("MISURE", "METERS"), "WIFI", "MQTT" };

void boot_anim_set_service_label(const char *label)
{
    stage_label[BOOT_STAGE_MQTT] = label;
}

/* ------------------------------------------------------------------ */
/* Primitive (formato SSD1306: fb[pagina*128 + x], bit y%8)           */
/* ------------------------------------------------------------------ */
static void px(uint8_t *fb, int x, int y, int on)
{
    if (x < 0 || x >= BOOT_ANIM_W || y < 0 || y >= BOOT_ANIM_H) return;
    uint8_t *b = &fb[(y >> 3) * BOOT_ANIM_W + x];
    if (on) *b |= (uint8_t)(1u << (y & 7));
    else    *b &= (uint8_t)~(1u << (y & 7));
}

static void fill_rect(uint8_t *fb, int x0, int y0, int x1, int y1, int on)
{
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) px(fb, x, y, on);
}

static int glyph_px(int g, int gx, int gy)
{
    if (gx < 0 || gx >= GLYPH_W || gy < 0 || gy >= GLYPH_H) return 0;
    return (glyph[g][gy] >> (GLYPH_W - 1 - gx)) & 1;
}

static void draw_text(uint8_t *fb, int x, int y, const char *s, int max_chars)
{
    for (int n = 0; *s && n < max_chars; s++, n++, x += 6) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x20 || c > 'Z') c = '?';
        const uint8_t *col = font5x7[c - 0x20];
        for (int i = 0; i < 5; i++)
            for (int j = 0; j < 7; j++)
                if (col[i] & (1u << j)) px(fb, x + i, y + j, 1);
    }
}

static int text_x_centered(const char *s)
{
    return (BOOT_ANIM_W - ((int)strlen(s) * 6 - 1)) / 2;
}

static float ease_out(float t)
{
    if (t <= 0) return 0;
    if (t >= 1) return 1;
    float u = 1 - t;
    return 1 - u * u * u;
}

/* ------------------------------------------------------------------ */
/* Una cella                                                          */
/* ------------------------------------------------------------------ */
static void draw_cell(uint8_t *fb, int i, int frame, float level, int ghost, int inverted)
{
    const int cx = CELL_X0 + i * (CELL_W + CELL_GAP);
    const int cy = CELL_Y0;
    const int full = level >= CELL_H - 0.01f;

    for (int x = 0; x < CELL_W; x++) {
        float wave = (level > 0.5f && !full) ? 1.3f * sinf(x * 0.45f + frame * 0.9f + i) : 0;
        int surface = CELL_H - (int)lroundf(level + wave);
        for (int y = 0; y < CELL_H; y++) {
            int letter = glyph_px(i, x - GLYPH_DX, y - GLYPH_DY);
            int on;
            if (level > 0.5f && y >= surface) on = !letter;           /* liquido, lettera nera */
            else on = ghost && letter && ((x + y) & 1);                 /* lettera spenta */
            if (inverted) on = !on;
            px(fb, cx + x, cy + y, on);
        }
    }
    if (level > 4 && !full) {                                          /* bolle */
        for (int b = 0; b < 2; b++) {
            int bx = cx + 7 + b * 17 + (int)(2 * sinf(frame * 0.7f + b * 2));
            int by = cy + CELL_H - 2 - ((frame * 3 + b * 9) % (int)level);
            if (by > cy + CELL_H - (int)level + 1) {
                px(fb, bx, by, 0);
                px(fb, bx + 1, by, 0);
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Macchina a stati                                                   */
/* ------------------------------------------------------------------ */
enum { C_IDLE, C_WAIT, C_FILL, C_FLASH, C_OK, C_DRAIN, C_FAILBLINK, C_FAIL };
enum { G_INTRO, G_CELLS, G_ALLFLASH, G_TEXT, G_END };

void boot_anim_init(boot_anim_t *a)
{
    memset(a, 0, sizeof(*a));
}

static void cell_enter(boot_anim_t *a, int phase)
{
    a->cell_phase[a->cell] = phase;
    a->cell_t = 0;
    a->level_from = a->level[a->cell];
}

bool boot_anim_step(boot_anim_t *a, const boot_stage_t stage[3],
                    uint8_t fb[BOOT_ANIM_FB_SIZE], bool *invert)
{
    const int f = a->frame;
    memset(fb, 0, BOOT_ANIM_FB_SIZE);
    *invert = false;
    if (a->global == G_END) return false;

    /* --- logica ----------------------------------------------------- */
    if (a->global == G_INTRO && f >= T_CELLS) {
        a->global = G_CELLS;
        a->cell = 0;
        cell_enter(a, C_WAIT);
    }

    if (a->global == G_CELLS) {
        int i = a->cell;
        float *lv = &a->level[i];
        int t = a->cell_t;
        switch (a->cell_phase[i]) {
        case C_WAIT: {
            /* sale verso il 70% con una curva che rallenta */
            *lv = CELL_H * 0.7f * (1 - expf(-t / 18.0f));
            boot_stage_t s = stage[i];
            if (t >= N_MAX_WAIT) s = BOOT_STAGE_FAIL;
            if (t >= N_MIN_WAIT && s == BOOT_STAGE_OK)   cell_enter(a, C_FILL);
            if (t >= N_MIN_WAIT && s == BOOT_STAGE_FAIL) cell_enter(a, C_DRAIN);
            break;
        }
        case C_FILL:
            *lv = a->level_from + (CELL_H - a->level_from) * ease_out((float)t / N_FILL);
            if (t >= N_FILL) { *lv = CELL_H; cell_enter(a, C_FLASH); }
            break;
        case C_FLASH:
            if (t >= N_FLASH) cell_enter(a, C_OK);
            break;
        case C_DRAIN:
            *lv = a->level_from * (1 - ease_out((float)t / N_DRAIN));
            if (t >= N_DRAIN) { *lv = 0; cell_enter(a, C_FAILBLINK); }
            break;
        case C_FAILBLINK:
            if (t >= N_FAILBLINK) cell_enter(a, C_FAIL);
            break;
        }
        a->cell_t++;
        /* cella finita: passa alla prossima o chiudi */
        if (a->cell_phase[i] == C_OK || a->cell_phase[i] == C_FAIL) {
            a->failed[i] = (a->cell_phase[i] == C_FAIL);
            if (i < 2) {
                a->cell = i + 1;
                cell_enter(a, C_WAIT);
            } else {
                a->all_ok = !a->failed[0] && !a->failed[1] && !a->failed[2];
                a->global = a->all_ok ? G_ALLFLASH : G_TEXT;
                a->global_t = 0;
            }
        }
    } else if (a->global == G_ALLFLASH) {
        if (++a->global_t >= N_ALLFLASH) { a->global = G_TEXT; a->global_t = 0; }
    } else if (a->global == G_TEXT) {
        a->global_t++;
        int hold = a->all_ok ? N_HOLD_OK : N_HOLD_FAIL;
        if (a->global_t >= 22 + hold) a->global = G_END;
    }

    /* --- disegno ---------------------------------------------------- */
    float k = ease_out((float)f / N_OUTLINE);
    int half = (int)lroundf(k * (BODY_X1 - BODY_X0) / 2.0f);
    int mid  = (BODY_X0 + BODY_X1) / 2;
    if (half > 0) {
        int x0 = mid - half, x1 = mid + half + 1;
        if (x1 > BODY_X1) x1 = BODY_X1;
        if (x0 < BODY_X0) x0 = BODY_X0;
        fill_rect(fb, x0, BODY_Y0, x1, BODY_Y0 + BORDER - 1, 1);
        fill_rect(fb, x0, BODY_Y1 - BORDER + 1, x1, BODY_Y1, 1);
        fill_rect(fb, x0, BODY_Y0, x0 + BORDER - 1, BODY_Y1, 1);
        fill_rect(fb, x1 - BORDER + 1, BODY_Y0, x1, BODY_Y1, 1);
    }
    if (f >= N_OUTLINE) fill_rect(fb, NUB_X0, NUB_Y0, NUB_X1, NUB_Y1, 1);

    if (f >= T_GHOST) {
        for (int i = 0; i < 3; i++) {
            int ph = a->cell_phase[i];
            int t = (i == a->cell && a->global == G_CELLS) ? a->cell_t : 0;
            int ghost = 1, inverted = 0;
            if (ph == C_FLASH) inverted = (t == 1 || t == 3);
            if (ph == C_FAILBLINK) ghost = (t / 4) & 1;
            draw_cell(fb, i, f, a->level[i], ghost, inverted);
        }
    }

    /* riga di testo */
    if (a->global == G_CELLS) {
        const char *lbl = stage_label[a->cell];
        int ph = a->cell_phase[a->cell];
        char line[24];
        if (ph == C_DRAIN || ph == C_FAILBLINK) snprintf(line, sizeof line, "%s NO", lbl);
        else if (ph == C_FILL || ph == C_FLASH) snprintf(line, sizeof line, "%s OK", lbl);
        else snprintf(line, sizeof line, "%s", lbl);
        int x = text_x_centered(lbl);
        draw_text(fb, x, TEXT_Y, line, 24);
        if (ph == C_WAIT) {                                   /* puntini animati */
            int dots = (f / 6) % 4;
            for (int d = 0; d < dots; d++) px(fb, x + (int)strlen(lbl) * 6 + 1 + d * 3, TEXT_Y + 6, 1);
        }
    } else if (a->global == G_ALLFLASH) {
        int t = a->global_t;
        *invert = (t == 0 || t == 1 || t == 4 || t == 5);
    } else if (a->global == G_TEXT) {
        char msg[32];
        if (a->all_ok) {
            snprintf(msg, sizeof msg, "ENERGY MANAGER");
        } else {
            int n = snprintf(msg, sizeof msg, "NO");
            for (int i = 0; i < 3; i++)
                if (a->failed[i]) n += snprintf(msg + n, sizeof msg - n, " %s", stage_label[i]);
        }
        draw_text(fb, text_x_centered(msg), TEXT_Y, msg, a->global_t + 1);
    }

    a->frame++;
    return true;
}

/* ================================================================== */
/* Parte ESP-IDF                                                      */
/* ================================================================== */
#if defined(ESP_PLATFORM) && !defined(EMS_DRAW_ONLY)   /* EMS_DRAW_ONLY: solo il disegno (versione ESPHome) */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "ssd1306.h"
#include "ssd1306_fb.h"

static const char *TAG = "boot_anim";
static SemaphoreHandle_t done_sem;
static volatile boot_stage_t stages[3];

static void boot_anim_task(void *arg)
{
    (void)arg;
    static uint8_t fb[BOOT_ANIM_FB_SIZE];
    static boot_anim_t a;
    bool invert = false, inverted = false;
    TickType_t last = xTaskGetTickCount();

    boot_anim_init(&a);
    ssd1306_fb_reset();
    for (;;) {
        boot_stage_t s[3] = { stages[0], stages[1], stages[2] };
        if (!boot_anim_step(&a, s, fb, &invert)) break;
        if (ssd1306_fb_flush(fb) != ESP_OK) {
            ESP_LOGW(TAG, "display non disponibile: animazione saltata");
            break;
        }
        if (invert != inverted) {
            ssd1306_fb_invert(invert);
            inverted = invert;
        }
        vTaskDelayUntil(&last, pdMS_TO_TICKS(BOOT_ANIM_FRAME_MS));
    }
    ssd1306_fb_invert(false);
    ssd1306_clear();
    xSemaphoreGive(done_sem);
    vTaskDelete(NULL);
}

void boot_anim_start(void)
{
    done_sem = xSemaphoreCreateBinary();
    xTaskCreate(boot_anim_task, "boot_anim", 3072, NULL, 4, NULL);
}

void boot_anim_set_stage(int index, boot_stage_t result)
{
    if (index >= 0 && index < 3) stages[index] = result;
}

void boot_anim_wait(void)
{
    if (!done_sem) return;
    xSemaphoreTake(done_sem, portMAX_DELAY);
    xSemaphoreGive(done_sem);
}
#endif /* ESP_PLATFORM */
