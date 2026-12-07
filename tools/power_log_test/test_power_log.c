/* Test sul PC della logica pura di ds1307.c e power_log.c */
#define _DEFAULT_SOURCE
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32   /* Windows: nomi diversi per setenv, gmtime_r e timegm */
#define setenv(n, v, o) _putenv_s((n), (v))
#define tzset _tzset
#define gmtime_r(t, tm) gmtime_s((tm), (t))
#define timegm _mkgmtime
#endif
#include "../../firmware/main/ds1307.h"
#include "../../firmware/main/power_log.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FALLITO: %s (riga %d)\n", #c, __LINE__); fails++; } } while (0)

int main(void)
{
    setenv("TZ", POWER_LOG_TZ, 1); tzset();

    /* BCD */
    for (int v = 0; v < 100; v++) CHECK(ds1307_bcd2bin(ds1307_bin2bcd((uint8_t)v)) == v);

    /* date: confronto con gmtime su 2024..2099, un punto ogni ~3 giorni + secondi sparsi */
    for (uint32_t e = 1704067200u; e < 4102444800u; e += 259201u) {
        uint8_t r[7];
        ds1307_epoch_to_regs(e, r);
        CHECK(ds1307_regs_to_epoch(r) == e);
        time_t t = e; struct tm tm; gmtime_r(&t, &tm);
        CHECK(ds1307_bcd2bin(r[4]) == tm.tm_mday);
        CHECK(ds1307_bcd2bin(r[5]) == tm.tm_mon + 1);
        CHECK(ds1307_bcd2bin(r[6]) == tm.tm_year - 100);
        CHECK(r[3] == tm.tm_wday + 1);
        CHECK(!(r[0] & 0x80));
    }
    /* oscillatore fermo e registri assurdi */
    { uint8_t r[7]; ds1307_epoch_to_regs(1765065600u, r); r[0] |= 0x80; CHECK(ds1307_regs_to_epoch(r) == 0); }
    { uint8_t r[7] = {0x00,0x00,0x00,0x01,0x00,0x01,0x24}; CHECK(ds1307_regs_to_epoch(r) == 0); }  /* giorno 0 */
    /* modalita' 12 ore: 11 PM del 7/12/2026 = 23:00 */
    { uint8_t r[7] = {0x00,0x00,0x40|0x20|0x11,0x02,0x07,0x12,0x26};
      struct tm tm = {0}; tm.tm_year = 126; tm.tm_mon = 11; tm.tm_mday = 7; tm.tm_hour = 23;
      CHECK(ds1307_regs_to_epoch(r) == (uint32_t)timegm(&tm)); }
    /* 12 AM = mezzanotte, 12 PM = mezzogiorno */
    { uint8_t r[7] = {0x00,0x00,0x40|0x12,0x02,0x07,0x12,0x26}; CHECK(ds1307_regs_to_epoch(r) % 86400u == 0); }
    { uint8_t r[7] = {0x00,0x00,0x40|0x20|0x12,0x02,0x07,0x12,0x26}; CHECK(ds1307_regs_to_epoch(r) % 86400u == 12*3600u); }

    /* battito */
    { uint8_t b[POWER_LOG_HB_LEN]; power_log_hb_encode(1765070000u, b);
      CHECK(power_log_hb_decode(b) == 1765070000u);
      b[3] ^= 1; CHECK(power_log_hb_decode(b) == 0);
      memset(b, 0xFF, sizeof b); CHECK(power_log_hb_decode(b) == 0);
      memset(b, 0, sizeof b); CHECK(power_log_hb_decode(b) == 0); }

    power_event_t ev;
    const uint32_t T = 1765065850u;   /* 7/12/2025 00:04:10 UTC */
    /* riavvio software: niente evento */
    CHECK(!power_log_boot_event(false, false, false, T, false, T + 100, &ev));
    /* primo avvio: niente evento */
    CHECK(!power_log_boot_event(true, false, true, T, false, T + 100, &ev));
    /* blackout con pila: tutto noto */
    CHECK(power_log_boot_event(true, false, false, T, false, T + 7800, &ev));
    CHECK(ev.start == T && ev.end == T + 7800 && ev.flags == 0 && power_log_duration(&ev) == 7800);
    /* blackout senza pila: fine nota dopo internet */
    CHECK(power_log_boot_event(true, false, false, T, true, 0, &ev));
    CHECK(ev.flags == (POWER_EV_END_UNKNOWN | POWER_EV_START_COARSE) && power_log_duration(&ev) == -1);
    power_log_resolve_end(&ev, T + 600);
    CHECK(ev.end == T + 600 && ev.flags == POWER_EV_START_COARSE && power_log_duration(&ev) == 600);
    /* nessun battito: inizio sconosciuto */
    CHECK(power_log_boot_event(true, true, false, 0, false, T, &ev));
    CHECK(ev.flags == (POWER_EV_START_UNKNOWN | POWER_EV_BROWNOUT) && ev.end == T);
    /* orologio incoerente (fine prima dell'inizio) */
    CHECK(power_log_boot_event(true, false, false, T, false, T - 50, &ev));
    CHECK(ev.start == 0 && (ev.flags & POWER_EV_START_UNKNOWN) && power_log_duration(&ev) == -1);
    /* ora di avvio non valida (1970): resta in attesa */
    CHECK(power_log_boot_event(true, false, false, T, false, 30, &ev));
    CHECK(ev.flags & POWER_EV_END_UNKNOWN);

    /* formattazione (ora locale Italia) */
    char s[24];
    power_log_fmt_time(T, s, sizeof s);           CHECK(strcmp(s, "07/12 01:04") == 0);
    power_log_fmt_time(1751328000u, s, sizeof s); CHECK(strcmp(s, "01/07 02:00") == 0);   /* estate: UTC+2 */
    power_log_fmt_time(0, s, sizeof s);           CHECK(strcmp(s, "--/-- --:--") == 0);
    power_log_fmt_duration(45, s, sizeof s, 0);    CHECK(strcmp(s, "45s") == 0);
    power_log_fmt_duration(720, s, sizeof s, 0);   CHECK(strcmp(s, "12m") == 0);
    power_log_fmt_duration(7800, s, sizeof s, 0);  CHECK(strcmp(s, "2h10m") == 0);
    power_log_fmt_duration(273600, s, sizeof s, 0);CHECK(strcmp(s, "3g04h") == 0);
    power_log_fmt_duration(273600, s, sizeof s, 1);CHECK(strcmp(s, "3d04h") == 0);
    power_log_fmt_duration(-1, s, sizeof s, 0);    CHECK(strcmp(s, "?") == 0);

    printf(fails ? "%d test falliti\n" : "Tutti i test superati\n", fails);
    return fails != 0;
}
