/* Simula un avvio sul PC e salva i fotogrammi in frames.bin
   (1024 byte + 1 byte inversione per fotogramma). Stima anche i byte I2C.
   Uso: host_preview <ms misure> <ms wifi> <ms mqtt>   (negativo = fallisce a quel tempo) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../firmware/main/boot_anim.h"
static boot_stage_t at(int ms_event, int now) {
    if (ms_event >= 0) return now >= ms_event ? BOOT_STAGE_OK : BOOT_STAGE_PENDING;
    return now >= -ms_event ? BOOT_STAGE_FAIL : BOOT_STAGE_PENDING;
}
int main(int argc, char **argv) {
    int ev[3] = {500, 3000, 4000};
    for (int i = 0; i < 3 && i + 1 < argc; i++) ev[i] = atoi(argv[i + 1]);
    static uint8_t fb[BOOT_ANIM_FB_SIZE], old[BOOT_ANIM_FB_SIZE];
    boot_anim_t a; boot_anim_init(&a);
    bool inv; FILE *f = fopen("frames.bin", "wb"); int n = 0, worst = 0, tot = 0;
    for (;; n++) {
        int now = n * BOOT_ANIM_FRAME_MS;
        boot_stage_t s[3] = { at(ev[0], now), at(ev[1], now), at(ev[2], now) };
        if (!boot_anim_step(&a, s, fb, &inv)) break;
        uint8_t b = inv; fwrite(fb, 1, sizeof fb, f); fwrite(&b, 1, 1, f);
        int bytes = 0;  /* stessa logica di ssd1306_fb_flush */
        for (int p = 0; p < 8; p++) { int x = 0; while (x < 128) {
            if (fb[p*128+x] == old[p*128+x]) { x++; continue; }
            int s0 = x, e = x, same = 0;
            for (x++; x < 128; x++) { if (fb[p*128+x] != old[p*128+x]) { e = x; same = 0; } else if (++same >= 6) break; }
            bytes += (e - s0 + 1) + 2 + 5 + 2; } }
        memcpy(old, fb, sizeof fb); tot += bytes; if (bytes > worst) worst = bytes;
    }
    fclose(f);
    printf("fotogrammi=%d durata=%.2fs  I2C peggiore=%d byte (~%.0f ms a 100kHz)  medio=%d byte\n",
           n, n * BOOT_ANIM_FRAME_MS / 1000.0, worst, worst * 9 / 100.0, tot / n);
    return 0;
}
