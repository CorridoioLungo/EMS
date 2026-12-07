/* Simulazione di piu' avvii con blackout: orologio, NVS, DS1307 e SNTP finti.
   Comandi in README.md. */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/time.h>
#ifdef _WIN32   /* Windows: niente --wrap del linker, setenv e gmtime_r */
#define setenv(n, v, o) _putenv_s((n), (v))
#define tzset _tzset
#define gmtime_r(t, tm) gmtime_s((tm), (t))
time_t __wrap_time(time_t *t);
int __wrap_settimeofday(const struct timeval *tv, const void *tz);
#define time(t) __wrap_time(t)
#define settimeofday(tv, tz) __wrap_settimeofday((tv), (tz))
#endif
#include "../../firmware/main/power_log.c"

/* ---- mondo finto ---- */
static uint32_t real;          /* ora vera UTC */
static uint32_t up;            /* secondi dall'avvio */
static int64_t sys_off;        /* ora di sistema = sys_off + up */
static int reset_reason;
static int internet_at = -1;   /* secondi dall'avvio in cui arriva l'ora da internet (-1 mai) */
static esp_sntp_time_cb_t sntp_cb;
static int rtc_present = 1, battery = 0, rtc_running = 0; static int64_t rtc_off;   /* ora RTC = real + rtc_off */
static uint8_t rtc_ram[56]; static int rtc_ram_valid;
static jmp_buf stop; static int run_left;
static void (*task_fn)(void *);

time_t __wrap_time(time_t *t) { time_t v = (time_t)(sys_off + up); if (t) *t = v; return v; }
int __wrap_settimeofday(const struct timeval *tv, const void *tz) { (void)tz; sys_off = (int64_t)tv->tv_sec - up; return 0; }
int64_t esp_timer_get_time(void) { return (int64_t)up * 1000000; }
esp_reset_reason_t esp_reset_reason(void) { return (esp_reset_reason_t)reset_reason; }
esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *c) { sntp_cb = c->sync_cb; return ESP_OK; }
int xTaskCreate(void (*f)(void *), const char *n, int s, void *a, int p, void *h) { (void)n;(void)s;(void)a;(void)p;(void)h; task_fn = f; return 1; }
void vTaskDelay(TickType_t t) {
    (void)t;
    if (--run_left < 0) longjmp(stop, 1);
    up++; real++;
    if (internet_at >= 0 && (int)up == internet_at) { struct timeval tv = { .tv_sec = real }; __wrap_settimeofday(&tv, NULL); sntp_cb(&tv); }
}

ds1307_state_t ds1307_read(uint32_t *e) {
    *e = 0; if (!rtc_present) return DS1307_ABSENT;
    if (!rtc_running) return DS1307_STOPPED;
    *e = (uint32_t)(real + rtc_off); return DS1307_RUNNING;
}
bool ds1307_write(uint32_t e) { if (!rtc_present) return false; rtc_running = 1; rtc_off = (int64_t)e - real; return true; }
bool ds1307_ram_read(uint8_t o, uint8_t *b, uint8_t l) { if (!rtc_present) return false; if (!rtc_ram_valid) memset(rtc_ram, 0xA5, sizeof rtc_ram); memcpy(b, rtc_ram + o, l); return true; }
bool ds1307_ram_write(uint8_t o, const uint8_t *b, uint8_t l) { if (!rtc_present) return false; memcpy(rtc_ram + o, b, l); rtc_ram_valid = 1; return true; }

/* NVS finta: poche chiavi per namespace unico */
static struct { char k[16]; uint8_t v[512]; size_t len; int used; } kv[8]; static int nvs_writes;
static int find(const char *k) { for (int i = 0; i < 8; i++) if (kv[i].used && !strcmp(kv[i].k, k)) return i; return -1; }
static esp_err_t put(const char *k, const void *v, size_t n) { int i = find(k); if (i < 0) for (i = 0; kv[i].used; i++); kv[i].used = 1; snprintf(kv[i].k, 16, "%s", k); memcpy(kv[i].v, v, n); kv[i].len = n; nvs_writes++; return 0; }
static esp_err_t get(const char *k, void *v, size_t *n) { int i = find(k); if (i < 0) return -1; if (*n < kv[i].len) return -1; memcpy(v, kv[i].v, kv[i].len); *n = kv[i].len; return 0; }
esp_err_t nvs_open(const char *a, nvs_open_mode_t m, nvs_handle_t *h) { (void)a;(void)m; *h = 1; return 0; }
void nvs_close(nvs_handle_t h) { (void)h; }
esp_err_t nvs_commit(nvs_handle_t h) { (void)h; return 0; }
esp_err_t nvs_get_u8(nvs_handle_t h, const char *k, uint8_t *v) { (void)h; size_t n = 1; return get(k, v, &n); }
esp_err_t nvs_set_u8(nvs_handle_t h, const char *k, uint8_t v) { (void)h; return put(k, &v, 1); }
esp_err_t nvs_get_u32(nvs_handle_t h, const char *k, uint32_t *v) { (void)h; size_t n = 4; return get(k, v, &n); }
esp_err_t nvs_set_u32(nvs_handle_t h, const char *k, uint32_t v) { (void)h; return put(k, &v, 4); }
esp_err_t nvs_get_blob(nvs_handle_t h, const char *k, void *v, size_t *n) { (void)h; return get(k, v, n); }
esp_err_t nvs_set_blob(nvs_handle_t h, const char *k, const void *v, size_t n) { (void)h; return put(k, v, n); }
esp_err_t nvs_erase_key(nvs_handle_t h, const char *k) { (void)h; int i = find(k); if (i >= 0) kv[i].used = 0; return 0; }

/* ---- un avvio: init + start + run secondi di funzionamento ---- */
static void boot(int reason, int seconds, int inet)
{
    up = 0; sys_off = 0; reset_reason = reason; internet_at = inet;
    count = 0; pending = -1; memset(&st, 0, sizeof st); sync_flag = false;
    memset(events, 0, sizeof events);
    power_log_init();
    power_log_start();
    run_left = seconds;
    if (!setjmp(stop)) task_fn(NULL);
}
/* blackout: corrente via per 'secs' secondi (con o senza pila nel DS1307) */
static void blackout(int secs)
{
    real += secs;
    if (!battery) { rtc_running = 0; rtc_ram_valid = 0; }
}

static int fails;
#define CHECK(c) do { if (!(c)) { printf("  FALLITO: %s (riga %d)\n", #c, __LINE__); fails++; } } while (0)
static void show(void) {
    power_event_t e[POWER_LOG_MAX]; int n = power_log_get(e, POWER_LOG_MAX);
    for (int i = 0; i < n; i++) { char a[16], b[16], d[16];
        power_log_fmt_time(e[i].start, a, sizeof a); power_log_fmt_time(e[i].end, b, sizeof b);
        power_log_fmt_duration(power_log_duration(&e[i]), d, sizeof d, 0);
        printf("    evento %d: %s -> %s  (%s) flag=%u\n", i, a, b, d, e[i].flags); }
}
static void reset_world(void) { memset(kv, 0, sizeof kv); rtc_running = 0; rtc_ram_valid = 0; nvs_writes = 0; }

int main(void)
{
    setenv("TZ", POWER_LOG_TZ, 1); tzset();
    const uint32_t T0 = 1765062000u;   /* 06/12/2025 23:00 UTC */
    char s[64];

    printf("\n== A. Senza pila, con internet ==\n");
    reset_world(); battery = 0; rtc_present = 1; real = T0;
    boot(ESP_RST_POWERON, 600, 20);                      /* primo avvio assoluto */
    CHECK(st.count == 0);
    uint32_t cut = real;
    blackout(7800);                                      /* 2h10m */
    uint32_t back = real;
    boot(ESP_RST_POWERON, 5, 30);                        /* ora non ancora nota */
    CHECK(count == 1 && (events[0].flags & POWER_EV_END_UNKNOWN));
    run_left = 60; if (!setjmp(stop)) task_fn(NULL);     /* arriva internet */
    show();
    CHECK(count == 1 && !(events[0].flags & POWER_EV_END_UNKNOWN));
    CHECK(events[0].end == back);
    CHECK(events[0].start <= cut && cut - events[0].start <= POWER_LOG_HB_NVS_S);
    CHECK(events[0].flags & POWER_EV_START_COARSE);
    power_log_json_last(s, sizeof s); printf("    json troncato a 64: %s\n", s);

    printf("\n== B. Senza pila e senza internet al ritorno ==\n");
    cut = real; blackout(300);
    boot(ESP_RST_POWERON, 120, -1);
    show();
    CHECK(count == 2 && (events[0].flags & POWER_EV_END_UNKNOWN) && events[0].start > 0);

    printf("\n== C. Riavvio software: nessun blackout ==\n");
    boot(ESP_RST_SW, 30, 5);
    CHECK(count == 2);

    printf("\n== D. Con pila ==\n");
    reset_world(); battery = 1; real = T0;
    boot(ESP_RST_POWERON, 600, 20);                      /* primo avvio: imposta l'ora nel DS1307 */
    cut = real; blackout(3600 * 50 + 125);               /* 2 giorni e 2h */
    back = real;
    boot(ESP_RST_POWERON, 30, -1);                       /* niente internet: basta il DS1307 */
    show();
    CHECK(count == 1 && events[0].end == back);
    CHECK(cut - events[0].start <= POWER_LOG_HB_RTC_S && !(events[0].flags & POWER_EV_START_COARSE));
    CHECK(st.rtc == POWER_RTC_BATTERY_OK);
    int w = nvs_writes; run_left = 600; if (!setjmp(stop)) task_fn(NULL);
    CHECK(nvs_writes == w);                              /* con la pila niente scritture in flash */
    CHECK(find("hb") < 0);

    printf("\n== E. La pila si scarica: niente inizio inventato ==\n");
    battery = 0; blackout(900);
    boot(ESP_RST_POWERON, 60, 10);
    show();
    CHECK(count == 2 && (events[0].flags & POWER_EV_START_UNKNOWN) && events[0].end == real - 60);

    printf("\n== F. DS1307 assente ==\n");
    reset_world(); battery = 0; rtc_present = 0; real = T0;
    boot(ESP_RST_POWERON, 300, 15);
    cut = real; blackout(60);
    boot(ESP_RST_POWERON, 100, 20);
    show();
    CHECK(count == 1 && events[0].end == real - 100 && cut - events[0].start <= POWER_LOG_HB_NVS_S);

    printf("\n== H. Tasto reset senza pila: l'orologio conta ancora, ma la pila non e' provata ==\n");
    reset_world(); battery = 0; rtc_present = 1; real = T0;
    boot(ESP_RST_POWERON, 600, 20);                      /* primo avvio: ora da internet nel DS1307 */
    real += 5;                                           /* reset: il DS1307 resta alimentato */
    boot(ESP_RST_POWERON, 120, -1);
    show();
    CHECK(count == 1 && power_log_duration(&events[0]) <= POWER_LOG_HB_RTC_S + 5);
    CHECK(st.rtc == POWER_RTC_RUNNING);                  /* non "pila OK" */
    CHECK(find("hb") >= 0);                              /* il battito in NVS continua */
    cut = real; blackout(1800);                          /* blackout vero, senza pila */
    boot(ESP_RST_POWERON, 60, 10);
    show();
    CHECK(count == 2 && events[0].start > 0 && cut - events[0].start <= POWER_LOG_HB_NVS_S);

    printf("\n== G. Usura flash senza pila: scritture in 24 h ==\n");
    reset_world(); rtc_present = 1; battery = 0; real = T0;
    boot(ESP_RST_POWERON, 86400, 10);
    printf("    scritture NVS in un giorno: %d\n", nvs_writes);
    CHECK(nvs_writes <= 86400 / POWER_LOG_HB_NVS_S + 5);

    printf("\n%s\n", fails ? "CI SONO ERRORI" : "Simulazione: tutto come previsto");
    return fails != 0;
}
