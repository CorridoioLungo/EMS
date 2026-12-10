/*
 * power_log.c - Storico dei blackout (vedi power_log.h)
 */

#include "power_log.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32   /* anteprime e test sul PC con Windows: niente localtime_r */
#define localtime_r(t, tm) localtime_s((tm), (t))
#endif

/* ================================================================== */
/* Logica pura                                                        */
/* ================================================================== */

bool power_log_boot_event(bool power_reset, bool brownout, bool first_boot,
                          uint32_t last_hb, bool hb_coarse, uint32_t boot_epoch,
                          power_event_t *ev)
{
    if (!power_reset || first_boot) return false;
    memset(ev, 0, sizeof(*ev));
    if (last_hb >= POWER_LOG_VALID_EPOCH) {
        ev->start = last_hb;
        if (hb_coarse) ev->flags |= POWER_EV_START_COARSE;
    } else {
        ev->flags |= POWER_EV_START_UNKNOWN;
    }
    if (brownout) ev->flags |= POWER_EV_BROWNOUT;
    ev->flags |= POWER_EV_END_UNKNOWN;
    power_log_resolve_end(ev, boot_epoch);
    return true;
}

void power_log_resolve_end(power_event_t *ev, uint32_t boot_epoch)
{
    if (!(ev->flags & POWER_EV_END_UNKNOWN) || boot_epoch < POWER_LOG_VALID_EPOCH) return;
    ev->end = boot_epoch;
    ev->flags &= (uint16_t)~POWER_EV_END_UNKNOWN;
    if (ev->start && ev->start > ev->end) {          /* orologio incoerente: inizio inaffidabile */
        ev->start = 0;
        ev->flags |= POWER_EV_START_UNKNOWN;
        ev->flags &= (uint16_t)~POWER_EV_START_COARSE;
    }
}

long power_log_duration(const power_event_t *ev)
{
    if (!ev->start || !ev->end || ev->end < ev->start) return -1;
    return (long)(ev->end - ev->start);
}

void power_log_fmt_time(uint32_t epoch, char *out, size_t n)
{
    if (epoch < POWER_LOG_VALID_EPOCH) { snprintf(out, n, "--/-- --:--"); return; }
    time_t t = (time_t)epoch;
    struct tm tm;
    localtime_r(&t, &tm);
    snprintf(out, n, "%02d/%02d %02d:%02d", tm.tm_mday, tm.tm_mon + 1, tm.tm_hour, tm.tm_min);
}

void power_log_fmt_duration(long s, char *out, size_t n, bool english)
{
    if (s < 0)          snprintf(out, n, "?");
    else if (s < 60)    snprintf(out, n, "%lds", s);
    else if (s < 3600)  snprintf(out, n, "%ldm", s / 60);
    else if (s < 86400) snprintf(out, n, "%ldh%02ldm", s / 3600, (s / 60) % 60);
    else                snprintf(out, n, english ? "%ldd%02ldh" : "%ldg%02ldh", s / 86400, (s / 3600) % 24);
}

static uint8_t crc8(const uint8_t *p, int n)
{
    uint8_t c = 0xFF;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++) c = (uint8_t)((c & 0x80) ? (c << 1) ^ 0x31 : c << 1);
    }
    return c;
}

void power_log_hb_encode(uint32_t epoch, uint8_t out[POWER_LOG_HB_LEN])
{
    out[0] = 'E';
    out[1] = 'M';
    for (int i = 0; i < 4; i++) out[2 + i] = (uint8_t)(epoch >> (8 * i));
    out[6] = crc8(out, 6);
}

uint32_t power_log_hb_decode(const uint8_t in[POWER_LOG_HB_LEN])
{
    if (in[0] != 'E' || in[1] != 'M' || crc8(in, 6) != in[6]) return 0;
    uint32_t e = 0;
    for (int i = 0; i < 4; i++) e |= (uint32_t)in[2 + i] << (8 * i);
    return e >= POWER_LOG_VALID_EPOCH ? e : 0;
}

/* ================================================================== */
/* Parte ESP-IDF                                                      */
/* ================================================================== */
#if defined(ESP_PLATFORM) && !defined(EMS_DRAW_ONLY)   /* EMS_DRAW_ONLY: solo il disegno (versione ESPHome) */
#include <stdlib.h>
#include <sys/time.h>
#include "ds1307.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"

static const char *TAG = "power_log";
#define NVS_NS "pwrlog"

static SemaphoreHandle_t lock;
static power_event_t events[POWER_LOG_MAX];
static int count;
static int pending = -1;                 /* evento con la fine ancora sconosciuta */
static power_log_status_t st;
static volatile bool sync_flag;

static uint32_t now_epoch(void) { return (uint32_t)time(NULL); }
static uint32_t uptime_s(void) { return (uint32_t)(esp_timer_get_time() / 1000000); }
static bool time_ok(void) { return now_epoch() >= POWER_LOG_VALID_EPOCH; }

static void save_events(void)          /* da chiamare con il lock preso */
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    if (count) nvs_set_blob(h, "ev", events, sizeof(power_event_t) * count);
    else nvs_erase_key(h, "ev");
    nvs_commit(h);
    nvs_close(h);
}

static void set_system_time(uint32_t epoch)
{
    struct timeval tv = { .tv_sec = (time_t)epoch, .tv_usec = 0 };
    settimeofday(&tv, NULL);
}

static const char *reason_text(int r)
{
    switch (r) {
    case ESP_RST_POWERON:  return "accensione";
    case ESP_RST_BROWNOUT: return "calo di tensione";
    case ESP_RST_SW:       return "riavvio software";
    case ESP_RST_PANIC:    return "crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:      return "watchdog";
    case ESP_RST_EXT:      return "reset esterno";
    case ESP_RST_DEEPSLEEP:return "deep sleep";
    default:               return "altro";
    }
}

void power_log_init(void)
{
    lock = xSemaphoreCreateMutex();
    setenv("TZ", POWER_LOG_TZ, 1);
    tzset();

    /* 1. ora dal DS1307 */
    uint32_t rtc_epoch = 0;
    ds1307_state_t ds = ds1307_read(&rtc_epoch);
    bool rtc_time_ok = ds == DS1307_RUNNING && rtc_epoch >= POWER_LOG_VALID_EPOCH;
    if (rtc_time_ok) set_system_time(rtc_epoch);

    /* 2. ultimo battito: RAM del DS1307 e NVS */
    uint32_t hb_rtc = 0, hb_nvs = 0;
    if (ds != DS1307_ABSENT) {
        uint8_t b[POWER_LOG_HB_LEN];
        if (ds1307_ram_read(0, b, sizeof b)) hb_rtc = power_log_hb_decode(b);
    }
    nvs_handle_t h;
    uint8_t init = 0;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_get_u8(h, "init", &init);
        nvs_get_u32(h, "hb", &hb_nvs);
        size_t len = sizeof(events);
        if (nvs_get_blob(h, "ev", events, &len) == ESP_OK) count = (int)(len / sizeof(power_event_t));
        if (!init) { nvs_set_u8(h, "init", 1); nvs_commit(h); }
        nvs_close(h);
    }
    if (hb_nvs < POWER_LOG_VALID_EPOCH) hb_nvs = 0;
    uint32_t last_hb = hb_rtc > hb_nvs ? hb_rtc : hb_nvs;
    bool coarse = hb_nvs > hb_rtc;

    /* 3. motivo dell'avvio */
    int reason = (int)esp_reset_reason();
    bool power = reason == ESP_RST_POWERON || reason == ESP_RST_BROWNOUT;
    uint32_t boot = time_ok() ? now_epoch() - uptime_s() : 0;

    power_event_t ev;
    if (power_log_boot_event(power, reason == ESP_RST_BROWNOUT, !init, last_hb, coarse, boot, &ev)) {
        memmove(&events[1], &events[0], sizeof(power_event_t) * (POWER_LOG_MAX - 1));
        events[0] = ev;
        if (count < POWER_LOG_MAX) count++;
        if (ev.flags & POWER_EV_END_UNKNOWN) pending = 0;
        save_events();
        char a[16], b[16], d[16];
        power_log_fmt_time(ev.start, a, sizeof a);
        power_log_fmt_time(ev.end, b, sizeof b);
        power_log_fmt_duration(power_log_duration(&ev), d, sizeof d, false);
        ESP_LOGW(TAG, "Blackout: da %s a %s (%s)%s", a, b, d,
                 (ev.flags & POWER_EV_END_UNKNOWN) ? ", fine in attesa dell'ora da internet" : "");
    }

    /* Pila OK solo se l'orologio ha contato da solo per un po': il tasto reset e il flash
       via USB sono anch'essi "accensioni", ma il DS1307 resta alimentato dalla scheda e conta
       anche senza pila. Dopo almeno 2 minuti senza battito, se conta ancora, la pila c'e'. */
    bool rtc_kept_time = power && rtc_time_ok && hb_rtc && rtc_epoch > hb_rtc + 120;
    st.rtc = ds == DS1307_ABSENT ? POWER_RTC_ABSENT : !rtc_time_ok ? POWER_RTC_STOPPED
           : rtc_kept_time ? POWER_RTC_BATTERY_OK : POWER_RTC_RUNNING;
    if (st.rtc == POWER_RTC_BATTERY_OK && hb_nvs && nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        /* da ora il battito va solo nel DS1307: un battito NVS vecchio, usato se un giorno
           la pila si scaricasse, darebbe un inizio sbagliato. Meglio "sconosciuto". */
        nvs_erase_key(h, "hb");
        nvs_commit(h);
        nvs_close(h);
    }
    st.time_valid = time_ok();
    st.reset_reason = reason;
    st.count = count;
    ESP_LOGI(TAG, "Avvio per %s; orologio %s; ora %s", reason_text(reason),
             st.rtc == POWER_RTC_ABSENT ? "assente" : st.rtc == POWER_RTC_STOPPED ? "fermo (pila?)" :
             st.rtc == POWER_RTC_BATTERY_OK ? "OK con pila" : "OK",
             st.time_valid ? "valida" : "in attesa di internet");
}

static void time_sync_cb(struct timeval *tv)
{
    (void)tv;
    sync_flag = true;                    /* gira nel task di lwIP: il lavoro lo fa power_task */
}

static void power_task(void *arg)
{
    (void)arg;
    uint32_t last_rtc_hb = 0, last_nvs_hb = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        uint32_t now = now_epoch();

        if (sync_flag) {
            sync_flag = false;
            bool wrote = st.rtc != POWER_RTC_ABSENT && ds1307_write(now);
            xSemaphoreTake(lock, portMAX_DELAY);
            st.synced = true;
            if (wrote && st.rtc == POWER_RTC_STOPPED) st.rtc = POWER_RTC_RUNNING;
            xSemaphoreGive(lock);
            ESP_LOGI(TAG, "Ora da internet%s", wrote ? ", scritta nel DS1307" : "");
        }

        if (now < POWER_LOG_VALID_EPOCH) continue;
        xSemaphoreTake(lock, portMAX_DELAY);
        st.time_valid = true;
        if (pending >= 0) {
            power_log_resolve_end(&events[pending], now - uptime_s());
            if (!(events[pending].flags & POWER_EV_END_UNKNOWN)) {
                char d[16];
                power_log_fmt_duration(power_log_duration(&events[pending]), d, sizeof d, false);
                ESP_LOGW(TAG, "Blackout completato con l'ora da internet: durata %s", d);
                pending = -1;
                save_events();
            }
        }
        power_rtc_t rtc = st.rtc;
        xSemaphoreGive(lock);

        /* battito */
        if ((rtc == POWER_RTC_RUNNING || rtc == POWER_RTC_BATTERY_OK) && now - last_rtc_hb >= POWER_LOG_HB_RTC_S) {
            uint8_t b[POWER_LOG_HB_LEN];
            power_log_hb_encode(now, b);
            if (ds1307_ram_write(0, b, sizeof b)) last_rtc_hb = now;
        }
        if (rtc != POWER_RTC_BATTERY_OK && now - last_nvs_hb >= POWER_LOG_HB_NVS_S) {
            nvs_handle_t h;
            if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
                nvs_set_u32(h, "hb", now);
                nvs_commit(h);
                nvs_close(h);
                last_nvs_hb = now;
            }
        }
    }
}

void power_log_start(void)
{
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    cfg.sync_cb = time_sync_cb;
    if (esp_netif_sntp_init(&cfg) != ESP_OK) ESP_LOGW(TAG, "SNTP non avviato");
    xTaskCreate(power_task, "power_log", 3072, NULL, 2, NULL);
}

void power_log_get_status(power_log_status_t *out)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    *out = st;
    out->count = count;
    xSemaphoreGive(lock);
}

int power_log_get(power_event_t *out, int max)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    int n = count < max ? count : max;
    memcpy(out, events, sizeof(power_event_t) * n);
    xSemaphoreGive(lock);
    return n;
}

void power_log_clear(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    count = 0;
    pending = -1;
    save_events();
    xSemaphoreGive(lock);
    ESP_LOGI(TAG, "Storico blackout cancellato");
}

/* ---- JSON ---- */
static const char *rtc_text(power_rtc_t r)
{
    return r == POWER_RTC_ABSENT ? "absent" : r == POWER_RTC_STOPPED ? "stopped"
         : r == POWER_RTC_BATTERY_OK ? "battery_ok" : "running";
}

static void iso_utc(uint32_t e, char *out, size_t n)   /* "2026-12-07T00:04:10+00:00" o null */
{
    if (e < POWER_LOG_VALID_EPOCH) { snprintf(out, n, "null"); return; }
    time_t t = (time_t)e;
    struct tm tm;
    gmtime_r(&t, &tm);
    if (!strftime(out, n, "\"%Y-%m-%dT%H:%M:%S+00:00\"", &tm)) snprintf(out, n, "null");
}

static void num_or_null(long v, bool ok, char *out, size_t n)
{
    if (ok) snprintf(out, n, "%ld", v);
    else snprintf(out, n, "null");
}

int power_log_json_last(char *out, size_t size)
{
    power_log_status_t s;
    power_event_t ev;
    power_log_get_status(&s);
    int n = power_log_get(&ev, 1);
    char a[40] = "null", b[40] = "null", d[24] = "null", ap[24] = "null";
    if (n) {
        long dur = power_log_duration(&ev);
        iso_utc(ev.start, a, sizeof a);
        iso_utc(ev.end, b, sizeof b);
        num_or_null(dur, dur >= 0, d, sizeof d);
        num_or_null((ev.flags & POWER_EV_START_COARSE) ? POWER_LOG_HB_NVS_S : POWER_LOG_HB_RTC_S,
                    ev.start != 0, ap, sizeof ap);
    }
    return snprintf(out, size,
                    "{\"count\":%d,\"start\":%s,\"end\":%s,\"duration_s\":%s,\"start_approx_s\":%s,"
                    "\"rtc\":\"%s\",\"time_valid\":%s}",
                    s.count, a, b, d, ap, rtc_text(s.rtc), s.time_valid ? "true" : "false");
}

int power_log_json_list(char *out, size_t size)
{
    power_log_status_t s;
    static power_event_t ev[POWER_LOG_MAX];   /* fuori dallo stack del server web */
    power_log_get_status(&s);
    int cnt = power_log_get(ev, POWER_LOG_MAX);
    size_t n = (size_t)snprintf(out, size, "{\"rtc\":\"%s\",\"time_valid\":%s,\"synced\":%s,\"events\":[",
                                rtc_text(s.rtc), s.time_valid ? "true" : "false", s.synced ? "true" : "false");
    for (int i = 0; i < cnt && n < size; i++) {
        char a[24], b[24], d[24];
        long dur = power_log_duration(&ev[i]);
        num_or_null((long)ev[i].start, ev[i].start != 0, a, sizeof a);
        num_or_null((long)ev[i].end, ev[i].end != 0, b, sizeof b);
        num_or_null(dur, dur >= 0, d, sizeof d);
        n += (size_t)snprintf(out + n, size - n, "%s{\"start\":%s,\"end\":%s,\"duration_s\":%s,\"flags\":%u}",
                              i ? "," : "", a, b, d, ev[i].flags);
    }
    if (n < size) n += (size_t)snprintf(out + n, size - n, "]}");
    return n < size ? (int)n : (int)size - 1;
}
#endif /* ESP_PLATFORM */
