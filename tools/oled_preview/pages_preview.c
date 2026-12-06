/* Anteprima sul PC: simula dati realistici e salva i fotogrammi in frames.bin.
   Uso: host_preview <scenario> <secondi>
   scenario 0 = immissione (sole pieno), 1 = prelievo (sera), 2 = notte, 3 = senza Wi-Fi */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../firmware/main/ui_pages.h"

static void load(ui_load_t *l, const char *n, int en, int on, int pr, int idle, int pw, int learned,
                 int prio, int mode, int since, int delta, int idle_rem)
{
    snprintf(l->name, sizeof l->name, "%s", n);
    l->enabled = en; l->on = on; l->probing = pr; l->idle = idle; l->power_w = pw;
    l->learned = learned; l->priority = prio; l->mode = mode; l->since_s = since;
    l->last_delta_w = delta; l->idle_remaining_s = idle_rem;
}

int main(int argc, char **argv)
{
    int sc = argc > 1 ? atoi(argv[1]) : 0;
    int secs = argc > 2 ? atoi(argv[2]) : 40;
    ui_data_t d; memset(&d, 0, sizeof d);
    load(&d.load[0], "Boiler",          1, 1, 0, 0, 1500, 1, 1, UI_MODE_AUTO, 754,  1480, 0);
    load(&d.load[1], "Boiler 2",        1, 0, 0, 0, 1200, 1, 2, UI_MODE_AUTO, 3900, 1190, 0);
    load(&d.load[2], "Pompa di calore", 1, 0, 1, 0, 0,    0, 3, UI_MODE_AUTO, 12,   0,    0);
    load(&d.load[3], "Lavatrice",       1, 0, 0, 1, 0,    0, 4, UI_MODE_AUTO, 95,   12,   300);
    load(&d.load[4], "",                0, 0, 0, 0, 0,    0, 5, UI_MODE_AUTO, -1,   0,    0);
    load(&d.load[5], "Deumidificatore", 1, 1, 0, 0, 300,  1, 6, UI_MODE_ON,   86400 + 3 * 3600, 310, 0);
    d.measure_ok = 1; d.wifi_ok = 1; d.mqtt_configured = 1; d.mqtt_ok = 1;
    snprintf(d.ip, sizeof d.ip, "192.168.1.50"); snprintf(d.ssid, sizeof d.ssid, "CasaMia"); d.rssi = -62;
    d.uptime_s = 2 * 86400 + 3 * 3600 + 14 * 60;
    if (sc == 3) { d.wifi_ok = 0; d.mqtt_ok = 0; }

    ui_pages_t ui; ui_pages_init(&ui);
    static uint8_t fb[UI_FB_SIZE], old[UI_FB_SIZE];
    FILE *f = fopen("frames.bin", "wb");
    int n = secs * 1000 / UI_FRAME_MS, worst = 0;
    for (int k = 0; k < n; k++) {
        float t = k * UI_FRAME_MS / 1000.0f;
        float wob = 60 * sinf(t * 0.7f);
        if (sc == 0 || sc == 3) { d.pv_w = 4020 + wob; d.house_w = 3010 - wob; }
        if (sc == 1)            { d.pv_w = 820 + wob;  d.house_w = 2140; }
        if (sc == 2)            { d.pv_w = 0;          d.house_w = 450 + wob; }
        d.grid_w = d.house_w - d.pv_w;
        d.uptime_s = 2 * 86400 + 3 * 3600 + 14 * 60 + (uint32_t)t;
        ui_pages_step(&ui, &d, fb);
        fwrite(fb, 1, sizeof fb, f);
        int bytes = 0;
        for (int p = 0; p < 8; p++) { int x = 0; while (x < 128) {
            if (fb[p*128+x] == old[p*128+x]) { x++; continue; }
            int s0 = x, e = x, same = 0;
            for (x++; x < 128; x++) { if (fb[p*128+x] != old[p*128+x]) { e = x; same = 0; } else if (++same >= 6) break; }
            bytes += (e - s0 + 1) + 9; } }
        if (k && bytes > worst) worst = bytes;
        memcpy(old, fb, sizeof fb);
    }
    fclose(f);
    printf("fotogrammi=%d  I2C peggiore=%d byte (~%.0f ms)\n", n, worst, worst * 9 / 100.0);
    return 0;
}
