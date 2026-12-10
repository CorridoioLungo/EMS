/*
 * ui_pages.c - Schermate a rotazione per l'OLED SSD1306 128x64 (vedi ui_pages.h)
 *
 * Il disegno e' C puro; la parte ESP-IDF (raccolta dati + task) e' in fondo,
 * compilata solo con ESP_PLATFORM.
 */

#include "ui_pages.h"
#include "lang.h"
#include "power_log.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Risorse                                                            */
/* ------------------------------------------------------------------ */
#define ICON_H 13
static const uint16_t icon_solar[ICON_H] = {  /* 14x13 */
    0x0FFC, /* ....########## */
    0x1248, /* ...#..#..#..#. */
    0x1248, /* ...#..#..#..#. */
    0x3FF0, /* ..##########.. */
    0x2490, /* ..#..#..#..#.. */
    0x4920, /* .#..#..#..#... */
    0x7FE0, /* .##########... */
    0x4920, /* .#..#..#..#... */
    0xFFC0, /* ##########.... */
    0x0600, /* .....##....... */
    0x0600, /* .....##....... */
    0x0F00, /* ....####...... */
    0x1F80, /* ...######..... */
};
static const uint16_t icon_home[ICON_H] = {  /* 13x13 */
    0x0200, /* ......#...... */
    0x0700, /* .....###..... */
    0x0D80, /* ....##.##.... */
    0x18C0, /* ...##...##... */
    0x3060, /* ..##.....##.. */
    0x6030, /* .##.......##. */
    0xFFF8, /* ############# */
    0x4010, /* .#.........#. */
    0x5DD0, /* .#.###.###.#. */
    0x55D0, /* .#.#.#.###.#. */
    0x5410, /* .#.#.#.....#. */
    0x5410, /* .#.#.#.....#. */
    0x7FF0, /* .###########. */
};
static const uint16_t icon_grid[ICON_H] = {  /* 13x13 */
    0x0200, /* ......#...... */
    0x0700, /* .....###..... */
    0xFFF8, /* ############# */
    0x4890, /* .#..#...#..#. */
    0x0D80, /* ....##.##.... */
    0x0A80, /* ....#.#.#.... */
    0x1FC0, /* ...#######... */
    0x0880, /* ....#...#.... */
    0x0D80, /* ....##.##.... */
    0x1240, /* ...#..#..#... */
    0x1540, /* ...#.#.#.#... */
    0x28A0, /* ..#.#...#.#.. */
    0x3060, /* ..##.....##.. */
};

/* Font 5x7 (stesso di ssd1306.c), ASCII 0x20..0x7E, colonne con bit0 in alto */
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
    {0x00,0x7F,0x41,0x41,0x00}, /* [ */
    {0x02,0x04,0x08,0x10,0x20}, /* backslash */
    {0x00,0x41,0x41,0x7F,0x00}, /* ] */
    {0x04,0x02,0x01,0x02,0x04}, /* ^ */
    {0x40,0x40,0x40,0x40,0x40}, /* _ */
    {0x00,0x01,0x02,0x04,0x00}, /* ` */
    {0x20,0x54,0x54,0x54,0x78}, /* a */
    {0x7F,0x48,0x44,0x44,0x38}, /* b */
    {0x38,0x44,0x44,0x44,0x20}, /* c */
    {0x38,0x44,0x44,0x48,0x7F}, /* d */
    {0x38,0x54,0x54,0x54,0x18}, /* e */
    {0x08,0x7E,0x09,0x01,0x02}, /* f */
    {0x08,0x14,0x54,0x54,0x3C}, /* g */
    {0x7F,0x08,0x04,0x04,0x78}, /* h */
    {0x00,0x44,0x7D,0x40,0x00}, /* i */
    {0x20,0x40,0x44,0x3D,0x00}, /* j */
    {0x00,0x7F,0x10,0x28,0x44}, /* k */
    {0x00,0x41,0x7F,0x40,0x00}, /* l */
    {0x7C,0x04,0x18,0x04,0x78}, /* m */
    {0x7C,0x08,0x04,0x04,0x78}, /* n */
    {0x38,0x44,0x44,0x44,0x38}, /* o */
    {0x7C,0x14,0x14,0x14,0x08}, /* p */
    {0x08,0x14,0x14,0x18,0x7C}, /* q */
    {0x7C,0x08,0x04,0x04,0x08}, /* r */
    {0x48,0x54,0x54,0x54,0x20}, /* s */
    {0x04,0x3F,0x44,0x40,0x20}, /* t */
    {0x3C,0x40,0x40,0x20,0x7C}, /* u */
    {0x1C,0x20,0x40,0x20,0x1C}, /* v */
    {0x3C,0x40,0x30,0x40,0x3C}, /* w */
    {0x44,0x28,0x10,0x28,0x44}, /* x */
    {0x0C,0x50,0x50,0x50,0x3C}, /* y */
    {0x44,0x64,0x54,0x4C,0x44}, /* z */
    {0x00,0x08,0x36,0x41,0x00}, /* { */
    {0x00,0x00,0x7F,0x00,0x00}, /* | */
    {0x00,0x41,0x36,0x08,0x00}, /* } */
    {0x02,0x01,0x02,0x04,0x02}, /* ~ */
};

#define INDICATOR_Y 60
#define FLOW_MIN_W  50          /* sotto questa potenza il flusso e' "fermo" */

/* ------------------------------------------------------------------ */
/* Primitive grafiche (fb[pagina*128 + x], bit y%8)                    */
/* ------------------------------------------------------------------ */
static void px(uint8_t *fb, int x, int y, int on)
{
    if (x < 0 || x >= UI_W || y < 0 || y >= UI_H) return;
    uint8_t *b = &fb[(y >> 3) * UI_W + x];
    if (on) *b |= (uint8_t)(1u << (y & 7));
    else    *b &= (uint8_t)~(1u << (y & 7));
}

static void fill_rect(uint8_t *fb, int x0, int y0, int x1, int y1, int on)
{
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) px(fb, x, y, on);
}

/* Testo 5x7; scale 1 o 2; on = 1 disegna, 0 cancella (testo su fondo pieno) */
static void text_s(uint8_t *fb, int x, int y, const char *s, int scale, int on)
{
    for (; *s; s++, x += 6 * scale) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x20 || c > 0x7E) c = '?';
        const uint8_t *col = font5x7[c - 0x20];
        for (int i = 0; i < 5; i++)
            for (int j = 0; j < 7; j++)
                if (col[i] & (1u << j))
                    fill_rect(fb, x + i * scale, y + j * scale,
                              x + i * scale + scale - 1, y + j * scale + scale - 1, on);
    }
}
static void text(uint8_t *fb, int x, int y, const char *s, int on) { text_s(fb, x, y, s, 1, on); }
static int  text_w(const char *s, int scale) { int n = (int)strlen(s); return n ? (n * 6 - 1) * scale : 0; }
static void text_c(uint8_t *fb, int cx, int y, const char *s, int scale, int on)
{
    text_s(fb, cx - text_w(s, scale) / 2, y, s, scale, on);
}

/* Rettangolo arrotondato: pieno o solo bordo, eventualmente a puntini */
static int in_rrect(int x, int y, int x0, int y0, int x1, int y1, int r)
{
    if (x < x0 || x > x1 || y < y0 || y > y1) return 0;
    int dx = x < x0 + r ? x0 + r - x : x > x1 - r ? x - (x1 - r) : 0;
    int dy = y < y0 + r ? y0 + r - y : y > y1 - r ? y - (y1 - r) : 0;
    return dx * dx + dy * dy <= r * r;
}
static void rrect(uint8_t *fb, int x0, int y0, int x1, int y1, int r, int fill, int dotted)
{
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            if (!in_rrect(x, y, x0, y0, x1, y1, r)) continue;
            int edge = !in_rrect(x - 1, y, x0, y0, x1, y1, r) || !in_rrect(x + 1, y, x0, y0, x1, y1, r) ||
                       !in_rrect(x, y - 1, x0, y0, x1, y1, r) || !in_rrect(x, y + 1, x0, y0, x1, y1, r);
            if (fill || (edge && (!dotted || ((x + y) & 1)))) px(fb, x, y, 1);
        }
}

/* Anello di raggio r e spessore th */
static void ring(uint8_t *fb, int cx, int cy, int r, int th)
{
    float ro = (r + 0.5f) * (r + 0.5f), ri = (r - th + 0.5f) * (r - th + 0.5f);
    for (int y = cy - r - 1; y <= cy + r + 1; y++)
        for (int x = cx - r - 1; x <= cx + r + 1; x++) {
            float d = (float)((x - cx) * (x - cx) + (y - cy) * (y - cy));
            if (d <= ro && d > ri) px(fb, x, y, 1);
        }
}

static void icon(uint8_t *fb, int cx, int cy, const uint16_t *ic, int w)
{
    int x0 = cx - w / 2, y0 = cy - ICON_H / 2;
    for (int y = 0; y < ICON_H; y++)
        for (int x = 0; x < w; x++)
            if (ic[y] & (0x8000u >> x)) px(fb, x0 + x, y0 + y, 1);
}

/* ------------------------------------------------------------------ */
/* Formattazione                                                      */
/* ------------------------------------------------------------------ */
/* Potenza arrotondata al centinaio di W: "4.0kW", "+0.8kW" */
static void fmt_kw(char *out, size_t n, float w, int show_sign)
{
    if (isnan(w)) { snprintf(out, n, "---"); return; }
    float kw = roundf(w / 100.0f) / 10.0f;
    if (fabsf(kw) < 0.05f) kw = 0.0f;
    snprintf(out, n, show_sign && kw != 0 ? "%+.1fkW" : "%.1fkW", kw);
}

static void fmt_dur(char *out, size_t n, long s)
{
    if (s < 60)         snprintf(out, n, "%lds", s);
    else if (s < 3600)  snprintf(out, n, "%ldm", s / 60);
    else if (s < 86400) snprintf(out, n, "%ldh%02ldm", s / 3600, (s / 60) % 60);
    else                snprintf(out, n, TR("%ldg%02ldh", "%ldd%02ldh"), s / 86400, (s / 3600) % 24);
}

static const char *mode_name(int m)
{
    return m == UI_MODE_ON ? TR("SEMPRE ON", "ALWAYS ON") : m == UI_MODE_OFF ? TR("SEMPRE OFF", "ALWAYS OFF") : "AUTO";
}

/* ------------------------------------------------------------------ */
/* A. Flussi di energia                                               */
/* ------------------------------------------------------------------ */
#define NODE_R 11
static const int PV_X = 64, PV_Y = 11;
static const int GR_X = 15, GR_Y = 38;
static const int HO_X = 112, HO_Y = 38;

/* Linea tra due nodi: tratteggiata se ferma, piena con "pacchetti" che
   scorrono nel verso del flusso se attiva (dir = +1 da a verso b, -1 inverso) */
static void flow_line(uint8_t *fb, int ax, int ay, int bx, int by, int active, int dir, int frame)
{
    float dx = (float)(bx - ax), dy = (float)(by - ay);
    float len = sqrtf(dx * dx + dy * dy);
    float ux = dx / len, uy = dy / len;
    /* partenza e arrivo sul bordo dei cerchi */
    float sx = ax + ux * (NODE_R + 3), sy = ay + uy * (NODE_R + 3);
    float L = len - 2 * (NODE_R + 3);
    for (int s = 0; s <= (int)L; s++)
        if (active || s % 3 == 0) px(fb, (int)lroundf(sx + ux * s), (int)lroundf(sy + uy * s), 1);
    if (!active) return;
    const int spacing = 10;
    int off = (frame * 2) % spacing;
    for (int s = off; s <= (int)L; s += spacing) {
        float p = dir > 0 ? (float)s : L - s;
        int qx = (int)lroundf(sx + ux * p), qy = (int)lroundf(sy + uy * p);
        fill_rect(fb, qx - 1, qy - 1, qx + 1, qy + 1, 1);
    }
}

static void page_flow(uint8_t *fb, const ui_data_t *d, int frame)
{
    float pv = isnan(d->pv_w) ? 0 : d->pv_w;
    float house = isnan(d->house_w) ? 0 : d->house_w;
    float grid = isnan(d->grid_w) ? 0 : d->grid_w;

    int pv_home = pv > FLOW_MIN_W && house > FLOW_MIN_W;
    int pv_grid = grid < -FLOW_MIN_W && pv > FLOW_MIN_W;        /* immissione */
    int grid_home = grid > FLOW_MIN_W;                            /* prelievo   */

    flow_line(fb, PV_X, PV_Y, HO_X, HO_Y, pv_home, +1, frame);
    flow_line(fb, PV_X, PV_Y, GR_X, GR_Y, pv_grid, +1, frame);
    flow_line(fb, GR_X, GR_Y, HO_X, HO_Y, grid_home, +1, frame);

    /* nodi: anello doppio quando partecipano a un flusso */
    ring(fb, PV_X, PV_Y, NODE_R, pv > FLOW_MIN_W ? 2 : 1);
    ring(fb, GR_X, GR_Y, NODE_R, fabsf(grid) > FLOW_MIN_W ? 2 : 1);
    ring(fb, HO_X, HO_Y, NODE_R, house > FLOW_MIN_W ? 2 : 1);
    icon(fb, PV_X, PV_Y, icon_solar, 14);
    icon(fb, GR_X, GR_Y, icon_grid, 13);
    icon(fb, HO_X, HO_Y, icon_home, 13);

    char s[16];
    int x;
    fmt_kw(s, sizeof s, d->pv_w, 0);
    text_c(fb, PV_X, 25, s, 1, 1);

    float g = d->grid_w;
    if (UI_GRID_SHOW_GAIN && !isnan(g)) g = -g;
    fmt_kw(s, sizeof s, g, 1);
    x = GR_X - text_w(s, 1) / 2; if (x < 0) x = 0;
    text(fb, x, 52, s, 1);

    fmt_kw(s, sizeof s, d->house_w, 0);
    x = HO_X - text_w(s, 1) / 2; if (x + text_w(s, 1) > UI_W - 1) x = UI_W - 1 - text_w(s, 1);
    text(fb, x, 52, s, 1);

    if (d->sim) text(fb, 0, 0, "SIM", 1);
}

/* ------------------------------------------------------------------ */
/* B. Le 6 prese                                                      */
/* ------------------------------------------------------------------ */
static void page_loads(uint8_t *fb, const ui_data_t *d, int frame)
{
    for (int i = 0; i < UI_LOADS; i++) {
        const ui_load_t *l = &d->load[i];
        int x0 = (i % 3) * 44, y0 = (i / 3) * 29;
        int x1 = x0 + 39, y1 = y0 + 26, cx = x0 + 20;
        int filled = l->enabled && (l->on || (l->probing && (frame / 5) % 2));
        char num[12], sub[12];
        snprintf(num, sizeof num, "%d", i + 1);

        if (!l->enabled)        snprintf(sub, sizeof sub, "--");
        else if (l->probing)    snprintf(sub, sizeof sub, TR("PROVA", "TEST"));
        else if (l->on)         { if (l->learned) snprintf(sub, sizeof sub, "%dW", l->power_w);
                                  else snprintf(sub, sizeof sub, "ON"); }
        else if (l->idle)       snprintf(sub, sizeof sub, TR("NA", "IDLE"));
        else                    snprintf(sub, sizeof sub, "OFF");

        rrect(fb, x0, y0, x1, y1, 4, filled, !l->enabled);
        text_c(fb, cx, y0 + 2, num, 2, !filled);
        text_c(fb, cx, y0 + 17, sub, 1, !filled);
    }
}

/* ------------------------------------------------------------------ */
/* C. Dettaglio di una presa                                          */
/* ------------------------------------------------------------------ */
static void page_load(uint8_t *fb, const ui_data_t *d, int i, int frame)
{
    const ui_load_t *l = &d->load[i];
    char s[32], t[16];

    fill_rect(fb, 0, 0, UI_W - 1, 10, 1);
    snprintf(s, sizeof s, "%d %.19s", i + 1, l->name);
    text(fb, 2, 2, s, 0);

    /* potenza appresa */
    if (l->learned) {
        snprintf(s, sizeof s, "%d W", l->power_w);
        text_s(fb, 2, 13, s, 2, 1);
    } else {
        text(fb, 2, 13, TR("Potenza", "Power"), 1);
        text(fb, 2, 21, TR("da misurare", "not measured"), 1);
    }

    /* pastiglia di stato */
    int filled = l->on || (l->probing && (frame / 5) % 2);
    const char *st = l->probing ? TR("PROVA", "TEST") : l->on ? "ON" : l->idle ? TR("NA", "IDLE") : "OFF";
    rrect(fb, 94, 13, 126, 27, 4, filled, 0);
    text_c(fb, 110, 17, st, 1, !filled);

    /* riga di stato */
    if (l->probing) {
        snprintf(s, sizeof s, TR("In prova: misuro...", "Testing: measuring"));
    } else if (l->on) {
        if (l->since_s >= 0) { fmt_dur(t, sizeof t, l->since_s); snprintf(s, sizeof s, TR("Accesa da %s", "On for %s"), t); }
        else snprintf(s, sizeof s, TR("Accesa", "On"));
    } else if (l->idle) {
        snprintf(s, sizeof s, TR("Non assorbe", "Not drawing"));
    } else {
        if (l->since_s >= 0) { fmt_dur(t, sizeof t, l->since_s); snprintf(s, sizeof s, TR("Spenta da %s", "Off for %s"), t); }
        else snprintf(s, sizeof s, TR("Spenta", "Off"));
    }
    text(fb, 2, 30, s, 1);

    snprintf(s, sizeof s, "Prio %d  %s", l->priority, mode_name(l->mode));
    text(fb, 2, 39, s, 1);

    if (l->idle) {
        fmt_dur(t, sizeof t, l->idle_remaining_s > 0 ? l->idle_remaining_s : 0);
        snprintf(s, sizeof s, TR("Riprovo tra %s", "Retry in %s"), t);
        text(fb, 2, 48, s, 1);
    } else if (!l->on && l->wait_on_s > 0) {   /* minimo spento: non si riaccende prima */
        fmt_dur(t, sizeof t, l->wait_on_s);
        snprintf(s, sizeof s, TR("Pronta tra %s", "Ready in %s"), t);
        text(fb, 2, 48, s, 1);
    } else if (l->last_delta_w) {
        snprintf(s, sizeof s, TR("Ultima misura %+dW", "Last test %+dW"), l->last_delta_w);
        text(fb, 2, 48, s, 1);
    }
}

/* ------------------------------------------------------------------ */
/* D. Dispositivo                                                     */
/* ------------------------------------------------------------------ */
static void page_info(uint8_t *fb, const ui_data_t *d)
{
    char s[32], t[16];
    int mqtt_bad = d->mqtt_configured && !d->mqtt_ok;
    int all_ok = d->measure_ok && d->wifi_ok && !mqtt_bad;
    const char *svc = d->svc ? d->svc : "MQTT";

    fill_rect(fb, 0, 0, UI_W - 1, 10, 1);
    text(fb, 2, 2, TR("DISPOSITIVO", "DEVICE"), 0);
    text(fb, UI_W - 2 - text_w(all_ok ? "OK" : "!", 1), 2, all_ok ? "OK" : "!", 0);

    snprintf(s, sizeof s, "IP   %s", d->wifi_ok ? d->ip : TR("non connesso", "not connected"));
    text(fb, 2, 13, s, 1);

    if (d->wifi_ok) snprintf(s, sizeof s, TR("Rete %.9s %ddBm", "Net  %.9s %ddBm"), d->ssid, d->rssi);
    else            snprintf(s, sizeof s, TR("Rete ---", "Net  ---"));
    text(fb, 2, 22, s, 1);

    fmt_dur(t, sizeof t, (long)d->uptime_s);
    snprintf(s, sizeof s, TR("Acceso da %s", "Uptime %s"), t);
    text(fb, 2, 31, s, 1);

    snprintf(s, sizeof s, TR("Misure %s  %s %s", "Meters %s  %s %s"),
             d->sim ? "SIM" : d->measure_ok ? "OK" : "NO", svc,
             !d->mqtt_configured ? "--" : d->mqtt_ok ? "OK" : "NO");
    text(fb, 2, 40, s, 1);

    if (all_ok) {
        snprintf(s, sizeof s, TR("Tutto OK", "All OK"));
    } else {
        int n = snprintf(s, sizeof s, TR("Controlla:", "Check:"));
        if (!d->measure_ok) n += snprintf(s + n, sizeof s - n, TR(" Misure", " Meters"));
        if (!d->wifi_ok)    n += snprintf(s + n, sizeof s - n, " WiFi");
        if (mqtt_bad)       n += snprintf(s + n, sizeof s - n, " %s", svc);
    }
    text(fb, 2, 49, s, 1);
}

/* ------------------------------------------------------------------ */
/* In azione                                                          */
/* ------------------------------------------------------------------ */
enum { A_NONE, A_ON, A_OFF, A_LEARN, A_SWAP, A_SHED, A_EVENT, A_CANCEL };

/* Bordo arrotondato tratteggiato che gira ("formiche che camminano"):
   la posizione lungo il perimetro si ricava dall'angolo rispetto al centro */
static void rrect_ants(uint8_t *fb, int x0, int y0, int x1, int y1, int r, int frame)
{
    float cx = (x0 + x1) / 2.0f, cy = (y0 + y1) / 2.0f;
    float perim = 2.0f * ((x1 - x0) + (y1 - y0));
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            if (!in_rrect(x, y, x0, y0, x1, y1, r)) continue;
            int edge = !in_rrect(x - 1, y, x0, y0, x1, y1, r) || !in_rrect(x + 1, y, x0, y0, x1, y1, r) ||
                       !in_rrect(x, y - 1, x0, y0, x1, y1, r) || !in_rrect(x, y + 1, x0, y0, x1, y1, r);
            if (!edge) continue;
            float a = atan2f(y - cy, x - cx);                     /* -pi..pi */
            int pos = (int)((a + 3.14159265f) / 6.2831853f * perim);
            if (((pos + frame) % 8) < 5) px(fb, x, y, 1);
        }
}

/* Riquadro della presa: 36x36 con il numero grande */
static void socket_box(uint8_t *fb, int i, int style, int frame, int grow)
{
    /* grow 0..5: animazione d'ingresso (il riquadro si allarga dal centro) */
    int half = 18 - (5 - (grow > 5 ? 5 : grow)) * 3;
    int cx = 20, cy = 31;
    int x0 = cx - half, x1 = cx + half - 1, y0 = cy - half, y1 = cy + half - 1;
    char num[12];
    snprintf(num, sizeof num, "%d", i + 1);
    int filled = style == 1 || (style == 3 && (frame / 4) % 2);
    if (style == 2) rrect_ants(fb, x0, y0, x1, y1, 5, frame);
    else if (style == 4) rrect(fb, x0, y0, x1, y1, 5, 0, 1);         /* annullato: puntini */
    else rrect(fb, x0, y0, x1, y1, 5, filled, 0);
    if (half >= 12) text_c(fb, cx, cy - 7, num, 2, !filled);
}

static void header(uint8_t *fb, const char *title, int blink_frame)
{
    int inv = blink_frame < 0 || (blink_frame / 3) % 2 == 0;
    if (inv) fill_rect(fb, 0, 0, UI_W - 1, 10, 1);
    text(fb, 2, 2, title, !inv);
}

static void progress(uint8_t *fb, float k)
{
    if (k < 0) k = 0;
    if (k > 1) k = 1;
    rrect(fb, 0, 56, UI_W - 1, 62, 2, 0, 0);
    int w = (int)lroundf(k * (UI_W - 5));
    if (w > 0) fill_rect(fb, 2, 58, 2 + w - 1, 60, 1);
}

/* Barra indeterminata: un blocco che va avanti e indietro */
static void progress_busy(uint8_t *fb, int frame)
{
    rrect(fb, 0, 56, UI_W - 1, 62, 2, 0, 0);
    int span = UI_W - 5 - 20, t = frame % (2 * span);
    int x = t < span ? t : 2 * span - t;
    fill_rect(fb, 2 + x, 58, 2 + x + 19, 60, 1);
}

/* ------------------------------------------------------------------ */
/* Configurazione WiFi: ha la precedenza su tutto, salvo il distacco   */
/* ------------------------------------------------------------------ */
static void view_setup(uint8_t *fb, const ui_data_t *d, int frame)
{
    char s[40];
    if (d->setup == 3) {
        header(fb, "WIFI OK", -1);
        snprintf(s, sizeof s, TR("Rete %.16s", "Net %.16s"), d->ssid);
        text(fb, 2, 14, s, 1);
        text(fb, 2, 28, TR("Configura da:", "Set up at:"), 1);
        // Una riga contiene 21 caratteri: "http://" + un IP lungo (es. 192.168.168.178) sono 22,
        // quindi in quel caso l'indirizzo va sulla riga sotto.
        snprintf(s, sizeof s, "http://%s", d->ip);
        if (strlen(s) <= 21) {
            text(fb, 2, 38, s, 1);
        } else {
            text(fb, 2, 38, "http://", 1);
            text(fb, 2, 48, d->ip, 1);
        }
        return;
    }
    header(fb, TR("CONFIGURA IL WIFI", "WIFI SETUP"), -1);
    if (d->setup == 2) {
        text(fb, 2, 14, TR("Collegamento a", "Connecting to"), 1);
        snprintf(s, sizeof s, "%.21s", d->ssid);
        text(fb, 2, 24, s, 1);
        text(fb, 2, 38, TR("Le prese funzionano", "Outlets still work"), 1);
        progress_busy(fb, frame);
        return;
    }
    if (d->ap_clients > 0) {
        text(fb, 2, 14, TR("Telefono collegato", "Phone connected"), 1);
        text(fb, 2, 26, TR("Scegli la rete", "Pick the network"), 1);
        text(fb, 2, 35, TR("dal telefono", "on the phone"), 1);
        snprintf(s, sizeof s, "(%s/wifi)", d->ap_ip);
        text(fb, 2, 48, s, 1);
        return;
    }
    text(fb, 2, 13, TR("Collegati alla rete", "Join the network"), 1);
    text_s(fb, 2, 22, d->ap_ssid, 1, 1);
    snprintf(s, sizeof s, "Password %s", d->ap_pass);
    text(fb, 2, 32, s, 1);
    if (d->setup_error[0]) {
        snprintf(s, sizeof s, "! %.19s", d->setup_error);
        text(fb, 2, 45, s, 1);
    } else {
        snprintf(s, sizeof s, TR("Poi %s", "Then %s"), d->ap_ip);
        text(fb, 2, 45, s, 1);
    }
    (void)frame;
}

static void name_line(uint8_t *fb, const ui_load_t *l, int y)
{
    char s[16];
    snprintf(s, sizeof s, "%.13s", l->name[0] ? l->name : TR("Presa", "Outlet"));
    text(fb, 44, y, s, 1);
}

/* Grafico del consumo degli ultimi secondi (x0..x1, y0..y1) */
static void chart(uint8_t *fb, const ui_pages_t *ui, int x0, int y0, int x1, int y1)
{
    int n = ui->hist_n < UI_HIST ? ui->hist_n : UI_HIST;
    int w = x1 - x0 + 1;
    if (n > w) n = w;
    if (n < 2) return;
    float lo = 1e9f, hi = -1e9f;
    for (int k = 0; k < n; k++) {
        float v = ui->hist[(ui->hist_n - 1 - k) % UI_HIST];
        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
    if (hi - lo < 200) { float m = (hi + lo) / 2; lo = m - 100; hi = m + 100; }
    for (int x = x0; x <= x1; x += 4) px(fb, x, y1, 1);           /* base tratteggiata */
    int prev_y = -1;
    for (int k = 0; k < n; k++) {
        float v = ui->hist[(ui->hist_n - 1 - k) % UI_HIST];
        int x = x1 - k;
        int y = y1 - 1 - (int)lroundf((v - lo) / (hi - lo) * (y1 - y0 - 1));
        if (prev_y >= 0) {
            int a = y < prev_y ? y : prev_y, b = y < prev_y ? prev_y : y;
            for (int yy = a; yy <= b; yy++) px(fb, x, yy, 1);
        } else px(fb, x, y, 1);
        prev_y = y;
    }
}

/* Presa che il controllore spegnerebbe: stessa regola di lowest_priority_on() */
static int off_victim(const ui_data_t *d)
{
    int best = -1;
    for (int i = 0; i < UI_LOADS; i++) {
        const ui_load_t *l = &d->load[i];
        if (!l->on || l->mode != UI_MODE_AUTO || l->since_s < d->min_on_s) continue;
        if (best < 0 || l->priority >= d->load[best].priority) best = i;
    }
    return best;
}

/* Quale azione mostrare adesso (in ordine di importanza) */
static int detect_action(const ui_data_t *d, int *load)
{
    *load = -1;
    if (d->shedding) return A_SHED;
    for (int i = 0; i < UI_LOADS; i++)
        if (d->load[i].on && d->load[i].learn != UI_LEARN_IDLE) { *load = i; return A_LEARN; }
    if (d->swapping && d->next_candidate >= 0) { *load = d->next_candidate; return A_SWAP; }
    if (d->off_timer_s > 0) {
        int v = off_victim(d);
        if (v >= 0) { *load = v; return A_OFF; }
    }
    if (d->on_timer_s > 0 && d->next_candidate >= 0 && d->next_candidate < UI_LOADS) {
        *load = d->next_candidate;
        return A_ON;
    }
    return A_NONE;
}

static void view_on(uint8_t *fb, const ui_pages_t *ui, const ui_data_t *d, int i)
{
    const ui_load_t *l = &d->load[i];
    char s[24], t[12];
    int probe = !l->learned;
    header(fb, probe ? TR("PROVO UNA PRESA", "TESTING OUTLET") : TR("ACCENDO", "SWITCHING ON"), -1);
    socket_box(fb, i, 2, ui->frame, ui->action_frames);
    name_line(fb, l, 14);
    int left = d->on_delay_s - d->on_timer_s;
    if (left < 0) left = 0;
    snprintf(s, sizeof s, TR("tra %ds", "in %ds"), left);
    text_s(fb, 44, 23, s, 2, 1);
    fmt_kw(t, sizeof t, isnan(d->grid_w) ? NAN : -d->grid_w, 0);
    snprintf(s, sizeof s, "Surplus %s", t);
    text(fb, 44, 39, s, 1);
    if (probe) snprintf(s, sizeof s, TR("Mai misurata", "Never measured"));
    else { fmt_kw(t, sizeof t, (float)(l->power_w + d->margin_w), 0); snprintf(s, sizeof s, TR("Serve   %s", "Needs   %s"), t); }
    text(fb, 44, 48, s, 1);
    progress(fb, d->on_delay_s > 0 ? (float)d->on_timer_s / d->on_delay_s : 1);
}

static void view_off(uint8_t *fb, const ui_pages_t *ui, const ui_data_t *d, int i)
{
    const ui_load_t *l = &d->load[i];
    char s[24], t[12];
    header(fb, TR("SPENGO", "SWITCHING OFF"), -1);
    socket_box(fb, i, 3, ui->frame, ui->action_frames);
    name_line(fb, l, 14);
    int left = d->off_delay_s - d->off_timer_s;
    if (left < 0) left = 0;
    snprintf(s, sizeof s, TR("tra %ds", "in %ds"), left);
    text_s(fb, 44, 23, s, 2, 1);
    fmt_kw(t, sizeof t, d->grid_w, 0);
    snprintf(s, sizeof s, TR("Prelievo %s", "Import %s"), t);
    text(fb, 44, 39, s, 1);
    fmt_kw(t, sizeof t, (float)d->off_import_w, 0);
    snprintf(s, sizeof s, TR("Soglia   %s", "Limit  %s"), t);
    text(fb, 44, 48, s, 1);
    progress(fb, d->off_delay_s > 0 ? (float)d->off_timer_s / d->off_delay_s : 1);
}

static void view_learn(uint8_t *fb, const ui_pages_t *ui, const ui_data_t *d, int i)
{
    const ui_load_t *l = &d->load[i];
    char s[24];
    header(fb, TR("MISURO LA PRESA", "MEASURING OUTLET"), -1);
    socket_box(fb, i, 1, ui->frame, ui->action_frames);
    name_line(fb, l, 14);
    int el = l->since_s < 0 ? 0 : l->since_s;
    if (l->learn == UI_LEARN_SETTLE) {
        int left = UI_LEARN_SETTLE_S - el;
        snprintf(s, sizeof s, TR("Si assesta %ds", "Settling %ds"), left < 0 ? 0 : left);
    } else {
        int n = el - UI_LEARN_SETTLE_S;
        if (n < 0) n = 0;
        if (n > UI_LEARN_SAMPLES) n = UI_LEARN_SAMPLES;
        snprintf(s, sizeof s, TR("Campioni %d/%d", "Samples %d/%d"), n, UI_LEARN_SAMPLES);
    }
    text(fb, 44, 23, s, 1);
    chart(fb, ui, 44, 32, UI_W - 1, 52);
    progress(fb, (float)el / (UI_LEARN_SETTLE_S + UI_LEARN_SAMPLES));
}

static void view_swap(uint8_t *fb, const ui_pages_t *ui, const ui_data_t *d, int i)
{
    header(fb, TR("SCAMBIO PRESE", "SWAPPING OUTLETS"), -1);
    socket_box(fb, i, 2, ui->frame, ui->action_frames);
    name_line(fb, &d->load[i], 14);
    text(fb, 44, 25, TR("Spengo le meno", "Switching off"), 1);
    text(fb, 44, 34, TR("importanti e", "less important"), 1);
    text(fb, 44, 43, TR("accendo questa", "for this one"), 1);
    progress_busy(fb, ui->frame * 3);
}

static void warning_icon(uint8_t *fb, int cx, int top, int h)
{
    for (int y = 0; y < h; y++) {
        int half = y * (h - 2) / (2 * (h - 1)) + 1;
        int edge = y >= h - 2;
        for (int x = -half; x <= half; x++)
            if (edge || x <= -half + 1 || x >= half - 1) px(fb, cx + x, top + y, 1);
    }
    fill_rect(fb, cx - 1, top + h / 3, cx + 1, top + h - 10, 1);      /* ! */
    fill_rect(fb, cx - 1, top + h - 7, cx + 1, top + h - 5, 1);
}

static void view_shed(uint8_t *fb, const ui_pages_t *ui, const ui_data_t *d)
{
    char s[24], t[12];
    header(fb, TR("DISTACCO!", "LOAD SHEDDING!"), ui->frame);
    warning_icon(fb, 20, 15, 34);
    text(fb, 44, 15, TR("Prelievo oltre", "Import above"), 1);
    text(fb, 44, 24, TR("il limite", "the limit"), 1);
    fmt_kw(t, sizeof t, d->grid_w, 0);
    text_s(fb, 44, 35, t, 2, 1);
    fmt_kw(t, sizeof t, (float)d->shed_w, 0);
    snprintf(s, sizeof s, TR("Limite %s", "Limit %s"), t);
    text(fb, 44, 53, s, 1);
}

static void view_event(uint8_t *fb, const ui_pages_t *ui, const ui_data_t *d)
{
    const ui_load_t *l = &d->load[ui->event_load];
    char s[24];
    int age = UI_EVENT_MS / UI_FRAME_MS - ui->event_frames;
    header(fb, ui->event_on ? TR("ACCESA", "SWITCHED ON") : TR("SPENTA", "SWITCHED OFF"), -1);
    socket_box(fb, ui->event_load, ui->event_on ? 1 : 0, ui->frame, age);
    name_line(fb, l, 14);
    if (l->learned) { snprintf(s, sizeof s, "%d W", l->power_w); text_s(fb, 44, 26, s, 2, 1); }
    text(fb, 44, 46, ui->event_on ? TR("Alimentata", "Powered") : TR("Non alimentata", "Not powered"), 1);
}

static void view_cancel(uint8_t *fb, const ui_pages_t *ui, const ui_data_t *d)
{
    int on = ui->cancel_type == A_ON;
    header(fb, on ? TR("ACCENSIONE ANNULLATA", "SWITCH-ON CANCELLED") : TR("SPEGNIMENTO ANNULLATO", "SWITCH-OFF CANCELLED"), -1);
    socket_box(fb, ui->cancel_load, 4, ui->frame, 5);
    name_line(fb, &d->load[ui->cancel_load], 14);
    text(fb, 44, 27, on ? TR("Il surplus", "Surplus no") : TR("Il prelievo", "Import is"), 1);
    text(fb, 44, 36, on ? TR("non basta piu'", "longer enough") : TR("e' rientrato", "back to normal"), 1);
}

/* Aggiorna lo stato delle azioni; ritorna true se va mostrata una vista d'azione */
static bool action_update_and_draw(ui_pages_t *ui, const ui_data_t *d, uint8_t *fb)
{
    /* storico del consumo, un campione al secondo */
    if (ui->frame % (1000 / UI_FRAME_MS) == 0) {
        float v = !isnan(d->house_w) ? d->house_w : !isnan(d->grid_w) ? d->grid_w : 0;
        ui->hist[ui->hist_n % UI_HIST] = v;
        ui->hist_n++;
    }

    /* commutazioni appena avvenute -> conferma */
    bool switched = false;
    if (ui->have_prev) {
        for (int i = 0; i < UI_LOADS; i++)
            if (d->load[i].enabled && d->load[i].on != ui->prev_on[i]) {
                ui->event_load = i;
                ui->event_on = d->load[i].on;
                ui->event_frames = UI_EVENT_MS / UI_FRAME_MS;
                switched = true;
            }
    }
    for (int i = 0; i < UI_LOADS; i++) ui->prev_on[i] = d->load[i].on;
    ui->have_prev = true;

    int load, type = detect_action(d, &load);

    /* accensione/spegnimento spariti senza commutazione -> annullati */
    if ((ui->last_type == A_ON || ui->last_type == A_OFF) && type != ui->last_type && !switched &&
        type == A_NONE) {
        ui->cancel_type = ui->last_type;
        ui->cancel_load = ui->last_load;
        ui->cancel_frames = UI_CANCEL_MS / UI_FRAME_MS;
    }
    if (switched || type != A_NONE) ui->cancel_frames = 0;
    ui->last_type = type;
    ui->last_load = load;

    int show = type;
    if (type != A_SHED && ui->event_frames > 0) show = A_EVENT;
    else if (type == A_NONE && ui->cancel_frames > 0) show = A_CANCEL;

    if (show != ui->action_type) ui->action_frames = 0;
    ui->action_type = show;
    ui->action_frames++;

    switch (show) {
    case A_ON:     view_on(fb, ui, d, load); break;
    case A_OFF:    view_off(fb, ui, d, load); break;
    case A_LEARN:  view_learn(fb, ui, d, load); break;
    case A_SWAP:   view_swap(fb, ui, d, load); break;
    case A_SHED:   view_shed(fb, ui, d); break;
    case A_EVENT:  view_event(fb, ui, d); break;
    case A_CANCEL: view_cancel(fb, ui, d); break;
    default: break;
    }
    if (ui->event_frames > 0) ui->event_frames--;
    if (ui->cancel_frames > 0 && show == A_CANCEL) ui->cancel_frames--;
    return show != A_NONE;
}

/* ------------------------------------------------------------------ */
/* E. Blackout (power_log)                                            */
/* ------------------------------------------------------------------ */
static void page_power(uint8_t *fb, const ui_data_t *d)
{
    char s[40], a[16], t[16];
    fill_rect(fb, 0, 0, UI_W - 1, 10, 1);
    text(fb, 2, 2, "BLACKOUT", 0);
    snprintf(s, sizeof s, "%d", d->power_count);
    text(fb, UI_W - 2 - text_w(s, 1), 2, s, 0);

    int rows = d->power_count < UI_POWER_ROWS ? d->power_count : UI_POWER_ROWS;
    for (int i = 0; i < rows; i++) {
        power_event_t ev = { .start = d->power_start[i], .end = d->power_end[i] };
        if (ev.start) {
            power_log_fmt_time(ev.start, a, sizeof a);
            power_log_fmt_duration(power_log_duration(&ev), t, sizeof t, EMS_LANG_EN);
            snprintf(s, sizeof s, "%s  %s", a, t);
        } else {
            power_log_fmt_time(ev.end, a, sizeof a);
            snprintf(s, sizeof s, TR("?? fino %s", "?? until %s"), a);
        }
        text(fb, 2, 13 + i * 9, s, 1);
    }

    const char *clk =
        !d->power_time_valid                 ? TR("Ora non valida", "Time not set")
      : d->power_rtc == POWER_RTC_BATTERY_OK ? TR("Orologio: pila OK", "Clock: battery OK")
      : d->power_rtc == POWER_RTC_RUNNING    ? TR("Orologio OK", "Clock OK")
      : d->power_rtc == POWER_RTC_STOPPED    ? TR("Orologio senza pila", "Clock: no battery")
      :                                        TR("Orologio assente", "No clock");
    text(fb, 2, 49, clk, 1);
}

/* ------------------------------------------------------------------ */
/* Rotazione                                                          */
/* ------------------------------------------------------------------ */
enum { P_FLOW = -1, P_LOADS = -2, P_INFO = -3, P_POWER = -4 };   /* >= 0: dettaglio presa i */

static int page_list(const ui_data_t *d, int *list)
{
    int n = 0;
    list[n++] = P_FLOW;
    list[n++] = P_LOADS;
    for (int i = 0; i < UI_LOADS; i++)
        if (d->load[i].enabled) list[n++] = i;
    if (d->power_count > 0) list[n++] = P_POWER;
    list[n++] = P_INFO;
    return n;
}

static int page_ms(int p)
{
    return p == P_FLOW ? UI_PAGE_FLOW_MS : p == P_LOADS ? UI_PAGE_LOADS_MS
         : p == P_INFO ? UI_PAGE_INFO_MS : p == P_POWER ? UI_PAGE_POWER_MS : UI_PAGE_LOAD_MS;
}

/* Puntini in fondo: trattino sulla pagina attuale */
static void indicator(uint8_t *fb, int n, int cur)
{
    const int dot = 2, dash = 8, gap = 3;
    int total = (n - 1) * dot + dash + (n - 1) * gap;
    int x = (UI_W - total) / 2;
    for (int i = 0; i < n; i++) {
        int w = i == cur ? dash : dot;
        fill_rect(fb, x, INDICATOR_Y, x + w - 1, INDICATOR_Y + 1, 1);
        x += w + gap;
    }
}

void ui_pages_init(ui_pages_t *ui)
{
    memset(ui, 0, sizeof(*ui));
    ui->event_load = ui->last_load = ui->cancel_load = -1;
}

void ui_pages_step(ui_pages_t *ui, const ui_data_t *d, uint8_t fb[UI_FB_SIZE])
{
    int list[UI_LOADS + 4];
    int n = page_list(d, list);
    if (ui->page >= n) { ui->page = 0; ui->page_frames = 0; }
    int p = list[ui->page];

    memset(fb, 0, UI_FB_SIZE);

    /* configurazione WiFi: resta sullo schermo finché serve (il distacco resta visibile) */
    if (d->setup && !d->shedding) {
        view_setup(fb, d, ui->frame);
        ui->frame++;
        return;
    }

    /* un'azione del controllore ha la precedenza: la rotazione resta in pausa */
    if (action_update_and_draw(ui, d, fb)) {
        ui->frame++;
        return;
    }

    if (p == P_FLOW)       page_flow(fb, d, ui->frame);
    else if (p == P_LOADS) page_loads(fb, d, ui->frame);
    else if (p == P_INFO)  page_info(fb, d);
    else if (p == P_POWER) page_power(fb, d);
    else                   page_load(fb, d, p, ui->frame);
    indicator(fb, n, ui->page);

    ui->frame++;
    if (++ui->page_frames * UI_FRAME_MS >= page_ms(p)) {
        ui->page = (ui->page + 1) % n;
        ui->page_frames = 0;
    }
}

/* ================================================================== */
/* Parte ESP-IDF                                                      */
/* ================================================================== */
#if defined(ESP_PLATFORM) && !defined(EMS_DRAW_ONLY)   /* EMS_DRAW_ONLY: solo il disegno (versione ESPHome) */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "config.h"
#include "controller.h"
#include "meter.h"
#include "mqtt_manager.h"
#include "settings.h"
#include "ssd1306_fb.h"
#include "nvs.h"
#include "wifi.h"
#if __has_include("boot_anim.h")
#include "boot_anim.h"
#define UI_HAS_BOOT_ANIM 1
#endif

_Static_assert(LOAD_COUNT == UI_LOADS, "UI_LOADS deve essere uguale a LOAD_COUNT");
_Static_assert(LOAD_NAME_LEN == UI_NAME_LEN, "UI_NAME_LEN deve essere uguale a LOAD_NAME_LEN");

static const char *TAG = "ui_pages";

static void collect(ui_data_t *d)
{
    static controller_status_t c;      /* grande: meglio fuori dallo stack */
    meter_data_t m;
    meter_get(&m);
    controller_get(&c);

    d->measure_ok = c.measure_ok;
    d->sim        = m.sim;
    d->grid_w     = c.measure_ok ? m.grid_w : NAN;
    d->house_w    = c.measure_ok ? m.house_w : NAN;
    d->pv_w       = m.pv_ok ? m.pv_w : NAN;

    for (int i = 0; i < UI_LOADS; i++) {
        const load_status_t *s = &c.load[i];
        ui_load_t *l = &d->load[i];
        memcpy(l->name, s->name, UI_NAME_LEN);
        l->name[UI_NAME_LEN - 1] = '\0';
        l->enabled = s->enabled;
        l->on = s->on;
        l->probing = s->probing;
        l->idle = s->idle;
        l->learned = s->learned;
        l->idle_remaining_s = s->idle_remaining_s;
        l->power_w = s->power_w;
        l->priority = s->priority;
        l->mode = s->mode;
        l->since_s = s->since_s;
        l->last_delta_w = s->last_delta_w;
        l->learn = s->learn;
        l->wait_on_s = s->wait_on_s;
    }

    static settings_t st;
    settings_get(&st);
    d->on_timer_s     = c.on_timer_s;
    d->off_timer_s    = c.off_timer_s;
    d->next_candidate = c.next_candidate;
    d->shedding       = c.shedding;
    d->swapping       = c.swapping;
    d->on_delay_s     = st.on_delay_s;
    d->off_delay_s    = st.off_delay_s;
    d->min_on_s       = st.min_on_s;
    d->margin_w       = st.margin_w;
    d->off_import_w   = st.off_import_w;
    d->shed_w         = st.shed_w;

    d->wifi_ok = false;
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip;
    if (netif && esp_netif_get_ip_info(netif, &ip) == ESP_OK && ip.ip.addr != 0) {
        snprintf(d->ip, sizeof d->ip, IPSTR, IP2STR(&ip.ip));
        d->wifi_ok = true;
    }
    wifi_ap_record_t ap;
    if (d->wifi_ok && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        snprintf(d->ssid, sizeof d->ssid, "%s", (const char *)ap.ssid);
        d->rssi = ap.rssi;
    } else {
        d->ssid[0] = '\0';
        d->rssi = 0;
    }

    wifi_setup_info_t w;
    wifi_get_setup_info(&w);
    d->setup = (int)w.state;
    snprintf(d->ap_ssid, sizeof d->ap_ssid, "%s", w.ap_ssid);
    snprintf(d->ap_pass, sizeof d->ap_pass, "%s", w.ap_pass);
    snprintf(d->ap_ip, sizeof d->ap_ip, "%s", w.ap_ip);
    snprintf(d->setup_error, sizeof d->setup_error, "%s", w.error);
    d->ap_clients = w.clients;
    if (w.state != WIFI_SETUP_OFF) {
        snprintf(d->ssid, sizeof d->ssid, "%s", w.ssid);   /* rete in prova o appena collegata */
        if (w.sta_connected) snprintf(d->ip, sizeof d->ip, "%s", w.ip);
    }

    d->mqtt_configured = mqtt_manager_configured();
    d->mqtt_ok = mqtt_manager_connected();
    d->uptime_s = (uint32_t)(esp_timer_get_time() / 1000000);

    power_log_status_t ps;
    power_event_t pe[UI_POWER_ROWS];
    power_log_get_status(&ps);
    int pn = power_log_get(pe, UI_POWER_ROWS);
    d->power_count = ps.count;
    d->power_rtc = (int)ps.rtc;
    d->power_time_valid = ps.time_valid;
    for (int i = 0; i < UI_POWER_ROWS; i++) {
        d->power_start[i] = i < pn ? pe[i].start : 0;
        d->power_end[i]   = i < pn ? pe[i].end : 0;
    }
}

#define UI_NVS_NS "ui"
static volatile bool display_on = true;

void ui_display_set(bool on)
{
    if (on == display_on) return;
    display_on = on;
    nvs_handle_t h;
    if (nvs_open(UI_NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, "on", on);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "Display %s", on ? "acceso" : "spento");
}

bool ui_display_get(void) { return display_on; }

static void ui_pages_task(void *arg)
{
    (void)arg;
    static uint8_t fb[UI_FB_SIZE];
    static ui_data_t data;
    static ui_pages_t ui;

#ifdef UI_HAS_BOOT_ANIM
    boot_anim_wait();                  /* lo schermo e' gia' stato pulito */
#endif
    ui_pages_init(&ui);
    ssd1306_fb_reset();
    TickType_t last = xTaskGetTickCount();
    bool panel_on = true;

    for (;;) {
        collect(&data);
        ui_pages_step(&ui, &data, fb);   /* anche da spento: le viste restano aggiornate */
        bool want = display_on || data.setup != 0;
        if (want != panel_on) {
            if (ssd1306_fb_power(want) == ESP_OK) panel_on = want;
            if (want) ssd1306_fb_invalidate();   /* al ritorno ridisegna tutto */
        }
        if (!panel_on) {
            vTaskDelayUntil(&last, pdMS_TO_TICKS(UI_FRAME_MS));
            continue;
        }
        if (ssd1306_fb_flush(fb) != ESP_OK) {
            /* display assente o errore I2C: riprova piu' tardi */
            ESP_LOGW(TAG, "display non risponde, riprovo tra 5 s");
            vTaskDelay(pdMS_TO_TICKS(5000));
            ssd1306_fb_invalidate();       /* al prossimo giro ridisegna tutto */
            last = xTaskGetTickCount();
            continue;
        }
        vTaskDelayUntil(&last, pdMS_TO_TICKS(UI_FRAME_MS));
    }
}

void ui_pages_start(void)
{
    nvs_handle_t h;
    uint8_t on = 1;
    if (nvs_open(UI_NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, "on", &on);
        nvs_close(h);
    }
    display_on = on != 0;
    xTaskCreate(ui_pages_task, "ui_pages", 4096, NULL, 3, NULL);
}
#endif /* ESP_PLATFORM */
