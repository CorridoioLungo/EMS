/* Anteprima delle viste "in azione": simula una sequenza del controllore.
   (la misura della presa e' accelerata 6x per tenere corta la GIF) */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../../firmware/main/ui_pages.h"

static void load(ui_load_t *l, const char *n, int en, int on, int pw, int prio, int mode, int since)
{
    memset(l, 0, sizeof *l);
    snprintf(l->name, sizeof l->name, "%s", n);
    l->enabled = en; l->on = on; l->power_w = pw; l->learned = pw > 0;
    l->priority = prio; l->mode = mode; l->since_s = since;
}

int main(void)
{
    ui_data_t d; memset(&d, 0, sizeof d);
    load(&d.load[0], "Boiler",          1, 1, 1500, 1, UI_MODE_AUTO, 754);
    load(&d.load[1], "Boiler 2",        1, 0, 1200, 2, UI_MODE_AUTO, 3900);
    load(&d.load[2], "Pompa di calore", 1, 0, 2000, 3, UI_MODE_AUTO, 600);
    load(&d.load[3], "Lavatrice",       1, 0, 0,    4, UI_MODE_AUTO, 95);
    load(&d.load[4], "",                0, 0, 0,    5, UI_MODE_AUTO, -1);
    load(&d.load[5], "Deumidificatore", 1, 1, 300,  6, UI_MODE_ON,   9000);
    d.measure_ok = 1; d.wifi_ok = 1; d.mqtt_configured = 1; d.mqtt_ok = 1;
    snprintf(d.ip, sizeof d.ip, "192.168.1.50"); snprintf(d.ssid, sizeof d.ssid, "CasaMia"); d.rssi = -62;
    d.on_delay_s = 8; d.off_delay_s = 6; d.min_on_s = 20; d.margin_w = 200; d.off_import_w = 200; d.shed_w = 3000;
    d.next_candidate = -1;

    ui_pages_t ui; ui_pages_init(&ui);
    static uint8_t fb[UI_FB_SIZE];
    FILE *f = fopen("frames.bin", "wb");
    float t_on2 = -1;
    for (int k = 0; k < 560; k++) {
        float t = k * UI_FRAME_MS / 1000.0f;
        float noise = 40 * sinf(t * 2.3f) + 25 * sinf(t * 5.1f);
        float pv = 4300, house = 2000 + noise;
        d.on_timer_s = d.off_timer_s = 0; d.next_candidate = -1; d.shedding = d.swapping = 0;

        /* 3-10 s: surplus sufficiente per Boiler 2 -> conto alla rovescia, poi accende */
        if (t >= 3 && t < 10) { d.next_candidate = 1; d.on_timer_s = (int)(t - 3) + 1; }
        if (t >= 10 && t_on2 < 0) { t_on2 = t; d.load[1].on = 1; }
        if (d.load[1].on) { house += 1200; d.load[1].since_s = (int)((t - t_on2) * 6); }
        /* 10-25 s: misura (accelerata) */
        if (d.load[1].on) {
            int el = d.load[1].since_s;
            d.load[1].learn = el < 30 ? UI_LEARN_SETTLE : el < 90 ? UI_LEARN_MEASURE : UI_LEARN_IDLE;
            if (el >= 90) d.load[1].last_delta_w = 1210;
        }
        /* 28-33 s: prelievo -> spegnimento in arrivo, poi annullato */
        if (t >= 28 && t < 33) { pv = 2900; d.off_timer_s = (int)(t - 28) + 1; }
        /* 35-41 s: prelievo di nuovo -> spegne Boiler 2 */
        if (t >= 35 && t < 41) { pv = 2900; d.off_timer_s = (int)(t - 35) + 1; }
        if (t >= 41 && d.load[1].on) { d.load[1].on = 0; d.load[1].since_s = 0; d.load[1].learn = 0; }
        if (t >= 41) { house -= 0; d.load[1].since_s = (int)(t - 41); }
        /* 44-47 s: distacco */
        if (t >= 44 && t < 47) { d.shedding = 1; pv = 300; house = 3600 + noise; }
        /* 48-52 s: scambio per la pompa di calore */
        if (t >= 48 && t < 52) { d.swapping = 1; d.next_candidate = 2; }

        d.pv_w = pv; d.house_w = house; d.grid_w = house - pv;
        ui_pages_step(&ui, &d, fb);
        fwrite(fb, 1, sizeof fb, f);
    }
    fclose(f);
    return 0;
}
