/*
 * wifi.c - WiFi in modalità stazione con configurazione dal telefono (vedi wifi.h).
 * Contiene: lettura/salvataggio della rete in NVS, la rete della scheda (SoftAP
 * "EMS-xxxx" con password casuale generata una volta), un piccolo server DNS che
 * risponde sempre 192.168.4.1 (così il telefono apre la pagina da solo) e il task
 * che gestisce tasto USER, tentativi di collegamento e spegnimento della rete.
 */

#include "wifi.h"
#include "lang.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/gpio.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "nvs.h"

static const char *TAG = "wifi";

#define NVS_NS              "wifi"
#define SETUP_BUTTON_GPIO   GPIO_NUM_0   // tasto USER della KC868-A6
#define BUTTON_HOLD_MS      5000
#define SETUP_AFTER_FAIL_S  180          // rete di casa assente da 3 min -> configurazione
#define SETUP_RETRY_S       120          // in configurazione: riprova la rete di casa (se nessun telefono è collegato)
#define CONNECT_TIMEOUT_S   40           // prova di una rete scelta dal telefono
#define DONE_AP_OFF_S       60           // dopo il collegamento la rete della scheda resta accesa ancora 60 s
#define IDLE_CLOSE_S        600          // configurazione aperta col tasto mentre si è collegati: chiude dopo 10 min senza telefoni
#define TASK_PERIOD_MS      200

static SemaphoreHandle_t lock;
static SemaphoreHandle_t scan_lock;
static wifi_setup_info_t info;
static char sta_pass[65];

// richieste dagli altri task, eseguite da wifi_task
static volatile bool req_setup;
static volatile bool req_creds;
static char req_ssid[33], req_pass[65];

static int64_t disconnected_since_us = 1;   // != 0: non collegata (1 = dall'avvio)
static int64_t setup_since_us, connect_started_us, done_at_us, last_retry_us, last_client_us;
static int last_reason;
static bool dns_started;
static bool retry_pending;                  // tentativo automatico della rete di casa in corso
// Cambiando rete da collegata, l'evento di disconnessione della vecchia rete arriva dopo che
// il nuovo collegamento è già partito: va ignorato (niente nuovo tentativo, niente cambio stato).
static volatile bool skip_next_disconnect;

static int64_t now_us(void) { return esp_timer_get_time(); }
static int secs_since(int64_t t) { return (int)((now_us() - t) / 1000000); }

static const char *reason_text(int r)
{
    switch (r) {
    case WIFI_REASON_NO_AP_FOUND:              return TR("rete non trovata", "network not found");
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:        return TR("password errata o segnale debole", "wrong password or weak signal");
    case 0:                                    return TR("nessuna risposta", "no answer");
    default:                                   return TR("collegamento non riuscito", "connection failed");
    }
}

// ---------------------------------------------------------------------------
// NVS
// ---------------------------------------------------------------------------
static void nvs_load(char *ssid, size_t ssid_n, char *pass, size_t pass_n, char *ap_pass, size_t ap_n)
{
    nvs_handle_t h;
    ssid[0] = pass[0] = ap_pass[0] = 0;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    size_t n = ssid_n;
    if (nvs_get_str(h, "ssid", ssid, &n) != ESP_OK) ssid[0] = 0;
    n = pass_n;
    if (nvs_get_str(h, "pass", pass, &n) != ESP_OK) pass[0] = 0;
    n = ap_n;
    if (nvs_get_str(h, "ap_pass", ap_pass, &n) != ESP_OK || strlen(ap_pass) < 8) {
        // password della rete della scheda: 8 cifre, generate una volta sola
        uint32_t r = esp_random() % 100000000u;
        snprintf(ap_pass, ap_n, "%08lu", (unsigned long)r);
        nvs_set_str(h, "ap_pass", ap_pass);
        nvs_commit(h);
    }
    nvs_close(h);
}

static void nvs_save_creds(const char *ssid, const char *pass)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, "ssid", ssid);
    nvs_set_str(h, "pass", pass);
    nvs_commit(h);
    nvs_close(h);
}

// ---------------------------------------------------------------------------
// DNS: in configurazione risponde a ogni nome con l'IP della scheda, così il
// telefono apre da solo la pagina (captive portal)
// ---------------------------------------------------------------------------
static void dns_task(void *arg)
{
    int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = htonl(INADDR_ANY) };
    if (s < 0 || bind(s, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "DNS: socket non disponibile");
        if (s >= 0) close(s);
        vTaskDelete(NULL);
        return;
    }
    uint8_t buf[512];
    for (;;) {
        struct sockaddr_in from;
        socklen_t fl = sizeof(from);
        int n = recvfrom(s, buf, sizeof(buf) - 16, 0, (struct sockaddr *)&from, &fl);
        if (n < 12) continue;

        uint8_t ip[4] = { 192, 168, 4, 1 };
        bool active;
        xSemaphoreTake(lock, portMAX_DELAY);
        active = info.state != WIFI_SETUP_OFF;
        unsigned a, b, c, d;
        if (sscanf(info.ap_ip, "%u.%u.%u.%u", &a, &b, &c, &d) == 4) {
            ip[0] = a; ip[1] = b; ip[2] = c; ip[3] = d;
        }
        xSemaphoreGive(lock);
        if (!active || (buf[2] & 0x80) || buf[4] != 0 || buf[5] == 0) continue;   // solo domande

        int p = 12;                                   // fine della prima domanda
        while (p < n && buf[p]) p += buf[p] + 1;
        p += 1;
        if (p + 4 > n) continue;
        uint16_t qtype = (uint16_t)(buf[p] << 8 | buf[p + 1]);
        p += 4;

        bool answer = qtype == 1;                     // record A
        buf[2] = 0x84 | (buf[2] & 0x01);              // risposta, autorevole, RD copiato
        buf[3] = 0x80;
        buf[4] = 0; buf[5] = 1;
        buf[6] = 0; buf[7] = answer ? 1 : 0;
        buf[8] = buf[9] = buf[10] = buf[11] = 0;
        int len = p;
        if (answer) {
            const uint8_t rr[] = { 0xC0, 0x0C, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x3C, 0x00, 0x04,
                                   ip[0], ip[1], ip[2], ip[3] };
            memcpy(buf + len, rr, sizeof(rr));
            len += sizeof(rr);
        }
        sendto(s, buf, len, 0, (struct sockaddr *)&from, fl);
    }
}

// ---------------------------------------------------------------------------
// Modalità configurazione
// ---------------------------------------------------------------------------
static void set_state(wifi_setup_state_t st)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    info.state = st;
    xSemaphoreGive(lock);
}

static void start_setup(const char *why)
{
    if (info.state != WIFI_SETUP_OFF) return;
    wifi_config_t ap = { 0 };
    xSemaphoreTake(lock, portMAX_DELAY);
    strncpy((char *)ap.ap.ssid, info.ap_ssid, sizeof(ap.ap.ssid) - 1);
    strncpy((char *)ap.ap.password, info.ap_pass, sizeof(ap.ap.password) - 1);
    info.clients = 0;
    xSemaphoreGive(lock);
    ap.ap.ssid_len = strlen((char *)ap.ap.ssid);
    ap.ap.channel = 1;
    ap.ap.max_connection = 4;
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;

    setup_since_us = last_retry_us = last_client_us = now_us();
    retry_pending = false;
    set_state(WIFI_SETUP_WAITING);   // prima di disconnettere: l'evento non deve riprovare

    esp_wifi_set_mode(WIFI_MODE_APSTA);
    esp_wifi_set_config(WIFI_IF_AP, &ap);
    // se la rete di casa non c'è, smette di cercarla: i tentativi cambiano canale e
    // farebbero cadere il telefono collegato alla scheda
    if (!info.sta_connected) esp_wifi_disconnect();
    if (!dns_started) {
        dns_started = xTaskCreate(dns_task, "dns", 3072, NULL, 4, NULL) == pdPASS;
    }
    ESP_LOGW(TAG, "Configurazione WiFi attiva (%s): collegarsi alla rete %s", why, info.ap_ssid);
}

static void stop_setup(void)
{
    esp_wifi_set_mode(WIFI_MODE_STA);
    set_state(WIFI_SETUP_OFF);
    ESP_LOGI(TAG, "Configurazione WiFi chiusa");
}

static void apply_sta_config(const char *ssid, const char *pass)
{
    wifi_config_t c = { 0 };
    strncpy((char *)c.sta.ssid, ssid, sizeof(c.sta.ssid) - 1);
    strncpy((char *)c.sta.password, pass, sizeof(c.sta.password) - 1);
    esp_wifi_set_config(WIFI_IF_STA, &c);
}

// ---------------------------------------------------------------------------
// Eventi
// ---------------------------------------------------------------------------
static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (info.has_credentials) esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *ev = data;
        last_reason = ev->reason;
        xSemaphoreTake(lock, portMAX_DELAY);
        bool was = info.sta_connected;
        info.sta_connected = false;
        info.ip[0] = 0;
        wifi_setup_state_t st = info.state;
        xSemaphoreGive(lock);
        if (skip_next_disconnect) {          // vecchia rete lasciata da wifi_task: già gestito
            skip_next_disconnect = false;
            return;
        }
        if (was || disconnected_since_us == 0) disconnected_since_us = now_us();
        // fuori dalla configurazione, o mentre prova la rete scelta, continua a riprovare
        if (info.has_credentials && (st == WIFI_SETUP_OFF || st == WIFI_SETUP_CONNECTING)) {
            ESP_LOGW(TAG, "Disconnesso (motivo %d), riprovo...", ev->reason);
            esp_wifi_connect();
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *ev = data;
        xSemaphoreTake(lock, portMAX_DELAY);
        info.sta_connected = true;
        snprintf(info.ip, sizeof(info.ip), IPSTR, IP2STR(&ev->ip_info.ip));
        info.error[0] = 0;
        xSemaphoreGive(lock);
        skip_next_disconnect = false;   // ormai collegata alla nuova rete: non ignorare più nulla
        disconnected_since_us = 0;
        ESP_LOGI(TAG, "Connesso, IP " IPSTR, IP2STR(&ev->ip_info.ip));
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) {
        xSemaphoreTake(lock, portMAX_DELAY);
        info.clients++;
        xSemaphoreGive(lock);
        last_client_us = now_us();
        ESP_LOGI(TAG, "Telefono collegato alla rete della scheda");
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STADISCONNECTED) {
        xSemaphoreTake(lock, portMAX_DELAY);
        if (info.clients > 0) info.clients--;
        xSemaphoreGive(lock);
        last_client_us = now_us();
    }
}

// ---------------------------------------------------------------------------
// Task: tasto, timeout, richieste dalla pagina web
// ---------------------------------------------------------------------------
static void wifi_task(void *arg)
{
    int held_ms = 0;
    bool seen_released = false;   // il tasto conta solo se è stato visto rilasciato dopo l'avvio
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(TASK_PERIOD_MS));

        // Tasto USER tenuto premuto 5 s
        if (gpio_get_level(SETUP_BUTTON_GPIO) == 0) {
            if (seen_released && (held_ms += TASK_PERIOD_MS) == BUTTON_HOLD_MS) {
                ESP_LOGW(TAG, "Tasto USER tenuto premuto");
                req_setup = true;
            }
        } else {
            seen_released = true;
            held_ms = 0;
        }

        if (req_setup) {
            req_setup = false;
            start_setup("richiesta");
        }

        if (req_creds) {
            char ssid[33], pass[65];
            xSemaphoreTake(lock, portMAX_DELAY);
            strcpy(ssid, req_ssid);
            strcpy(pass, req_pass);
            req_creds = false;
            strcpy(info.ssid, ssid);
            info.has_credentials = true;
            info.error[0] = 0;
            if (info.state != WIFI_SETUP_OFF) info.state = WIFI_SETUP_CONNECTING;
            // Da qui conta solo un nuovo IP: se era già collegata, la disconnessione arriva
            // in ritardo e senza questo lo stato passerebbe subito a "collegata".
            skip_next_disconnect = info.sta_connected;
            info.sta_connected = false;
            info.ip[0] = 0;
            xSemaphoreGive(lock);
            disconnected_since_us = now_us();
            strcpy(sta_pass, pass);
            nvs_save_creds(ssid, pass);
            ESP_LOGI(TAG, "Nuova rete di casa salvata, provo a collegarmi");
            esp_wifi_disconnect();
            apply_sta_config(ssid, pass);
            connect_started_us = now_us();
            last_reason = 0;
            esp_wifi_connect();
        }

        wifi_setup_state_t st = info.state;
        bool connected = info.sta_connected;
        int clients = info.clients;

        switch (st) {
        case WIFI_SETUP_OFF:
            if (!info.has_credentials) {
                start_setup("nessuna rete configurata");
            } else if (!connected && disconnected_since_us && secs_since(disconnected_since_us) >= SETUP_AFTER_FAIL_S) {
                start_setup("rete di casa assente");
            }
            break;

        case WIFI_SETUP_WAITING:
            if (connected && retry_pending) {
                retry_pending = false;              // la rete di casa è tornata da sola
                done_at_us = now_us();
                set_state(WIFI_SETUP_DONE);
            } else if (connected && clients == 0 && secs_since(last_client_us) >= IDLE_CLOSE_S) {
                stop_setup();                       // aperta col tasto e mai usata
            } else if (!connected && info.has_credentials && clients == 0
                       && secs_since(last_retry_us) >= SETUP_RETRY_S) {
                last_retry_us = now_us();           // la rete di casa è tornata? (es. router riacceso)
                retry_pending = true;
                esp_wifi_connect();
            } else if (retry_pending && secs_since(last_retry_us) >= 30) {
                retry_pending = false;
            }
            break;

        case WIFI_SETUP_CONNECTING:
            if (connected) {
                done_at_us = now_us();
                set_state(WIFI_SETUP_DONE);
                ESP_LOGI(TAG, "Collegata alla nuova rete");
            } else if (secs_since(connect_started_us) >= CONNECT_TIMEOUT_S) {
                xSemaphoreTake(lock, portMAX_DELAY);
                snprintf(info.error, sizeof(info.error), "%s", reason_text(last_reason));
                info.state = WIFI_SETUP_WAITING;
                xSemaphoreGive(lock);
                esp_wifi_disconnect();
                last_retry_us = now_us();
                ESP_LOGW(TAG, "Nuova rete: %s (motivo %d)", reason_text(last_reason), last_reason);
            }
            break;

        case WIFI_SETUP_DONE:
            if (!connected) {
                set_state(WIFI_SETUP_WAITING);
            } else if (secs_since(done_at_us) >= DONE_AP_OFF_S) {
                stop_setup();
            }
            break;
        }
    }
}

// ---------------------------------------------------------------------------
// API
// ---------------------------------------------------------------------------
esp_err_t wifi_init_sta(const char *fallback_ssid, const char *fallback_pass)
{
    lock = xSemaphoreCreateMutex();
    scan_lock = xSemaphoreCreateMutex();
    memset(&info, 0, sizeof(info));

    char ssid[33], pass[65];
    nvs_load(ssid, sizeof(ssid), pass, sizeof(pass), info.ap_pass, sizeof(info.ap_pass));
    const char *source = "salvata";
    if (!ssid[0] && fallback_ssid && fallback_ssid[0] && strcmp(fallback_ssid, "YOUR_SSID") != 0) {
        snprintf(ssid, sizeof(ssid), "%s", fallback_ssid);
        snprintf(pass, sizeof(pass), "%s", fallback_pass ? fallback_pass : "");
        source = "di secrets.h";
    }
    info.has_credentials = ssid[0] != 0;
    strcpy(info.ssid, ssid);
    strcpy(sta_pass, pass);

    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(info.ap_ssid, sizeof(info.ap_ssid), "EMS-%02X%02X", mac[4], mac[5]);
    strcpy(info.ap_ip, "192.168.4.1");

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    esp_wifi_set_storage(WIFI_STORAGE_RAM);   // le reti le salva questo modulo, in NVS "wifi"

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    if (info.has_credentials) apply_sta_config(ssid, pass);
    ESP_ERROR_CHECK(esp_wifi_start());   // la connessione parte da WIFI_EVENT_STA_START

    gpio_config_t io = {
        .pin_bit_mask = 1ULL << SETUP_BUTTON_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&io);

    if (info.has_credentials) ESP_LOGI(TAG, "WiFi avviato, connessione alla rete %s", source);
    else ESP_LOGW(TAG, "WiFi avviato, nessuna rete di casa configurata");

    xTaskCreate(wifi_task, "wifi_setup", 4096, NULL, 4, NULL);
    return ESP_OK;
}

void wifi_get_setup_info(wifi_setup_info_t *out)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    *out = info;
    xSemaphoreGive(lock);
}

esp_err_t wifi_set_credentials(const char *ssid, const char *pass)
{
    if (!ssid || !ssid[0] || strlen(ssid) > 32 || !pass || strlen(pass) > 64) return ESP_ERR_INVALID_ARG;
    if (pass[0] && strlen(pass) < 8) return ESP_ERR_INVALID_ARG;   // WPA2: almeno 8 caratteri
    xSemaphoreTake(lock, portMAX_DELAY);
    strcpy(req_ssid, ssid);
    strcpy(req_pass, pass);
    req_creds = true;
    xSemaphoreGive(lock);
    return ESP_OK;
}

void wifi_start_setup(void)
{
    req_setup = true;
}

int wifi_scan(wifi_ap_record_t *out, int max)
{
    if (info.state == WIFI_SETUP_CONNECTING) return 0;   // non disturbare il collegamento
    xSemaphoreTake(scan_lock, portMAX_DELAY);
    int found = 0;
    wifi_scan_config_t sc = { .show_hidden = false };
    if (esp_wifi_scan_start(&sc, true) == ESP_OK) {
        uint16_t n = 0;
        esp_wifi_scan_get_ap_num(&n);
        wifi_ap_record_t *all = calloc(n ? n : 1, sizeof(wifi_ap_record_t));
        if (all) {
            esp_wifi_scan_get_ap_records(&n, all);   // già in ordine di segnale
            for (int i = 0; i < n && found < max; i++) {
                if (!all[i].ssid[0]) continue;
                bool dup = false;
                for (int j = 0; j < found && !dup; j++) dup = strcmp((char *)out[j].ssid, (char *)all[i].ssid) == 0;
                if (!dup) out[found++] = all[i];
            }
            free(all);
        } else {
            esp_wifi_clear_ap_list();
        }
    }
    xSemaphoreGive(scan_lock);
    return found;
}
