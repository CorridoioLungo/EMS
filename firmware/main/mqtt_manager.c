/*
 * mqtt_manager.c - Client MQTT e integrazione con Home Assistant (vedi mqtt_manager.h).
 *
 * Topic (base ems/<id>, id ricavato dal MAC, es. ems_1a2b3c):
 *   status                      online / offline (LWT)
 *   sensor/<nome>               misure: grid_power, pv_power, house_power, voltage, energie
 *   ctrl                        JSON: stato del controllo, ultimo evento, distacco, misure
 *   load/<n>                    JSON per presa: modalità, accesa, stato, potenza misurata
 *   load/<n>/mode/set           comando: AUTO / OFF / ON
 *   load/<n>/forget             comando: rimisura la presa
 *   params                      JSON con tutti i parametri
 *   param/<nome>/set            comando: nuovo valore di un parametro
 *   power                       JSON: ultimo blackout (inizio, fine, durata) e orologio
 *   display                     ON / OFF;  display/set: comando
 * Discovery: homeassistant/<tipo>/<id>/<oggetto>/config (retained).
 *
 * Thread: l'handler degli eventi gira nel task di esp-mqtt e non prende il lock (così
 * distruggere il client da un altro task non può bloccarsi); tutto il resto delle
 * pubblicazioni avviene in mqtt_manager_tick(), chiamata da un solo task.
 */

#include "mqtt_manager.h"
#include "lang.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "config.h"
#include "controller.h"
#include "meter.h"
#include "relay.h"
#include "power_log.h"
#include "settings.h"
#include "ui_pages.h"
#include "wifi.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "mqtt_client.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "MQTT";
#define NVS_NS "mqtt"

static SemaphoreHandle_t lock;               // client e configurazione
static esp_mqtt_client_handle_t client;
static volatile bool connected;
static volatile bool need_announce;          // appena collegato: discovery e stato completi
static char dev_id[24], base[40], status_topic[64];
static char cfg_uri[128], cfg_user[64], cfg_pass[64];
static char last_error[48];

// ---------------------------------------------------------------------------
// Utilità
// ---------------------------------------------------------------------------

// Copia s in out come stringa JSON (con virgolette ed escape)
static void json_str(char *out, size_t size, const char *s)
{
    size_t n = 0;
    out[n++] = '"';
    for (; *s && n + 8 < size; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { out[n++] = '\\'; out[n++] = (char)c; }
        else if (c < 0x20) n += snprintf(out + n, size - n, "\\u%04x", c);
        else out[n++] = (char)c;
    }
    out[n++] = '"';
    out[n] = 0;
}

static void pub(const char *topic, const char *payload, bool retain)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    if (client && connected) esp_mqtt_client_publish(client, topic, payload, 0, 0, retain ? 1 : 0);
    xSemaphoreGive(lock);
}

esp_err_t mqtt_manager_publish(const char *topic, const char *payload, bool retain)
{
    if (!connected) return ESP_ERR_INVALID_STATE;
    pub(topic, payload, retain);
    return ESP_OK;
}

bool mqtt_manager_connected(void) { return connected; }
bool mqtt_manager_configured(void) { return cfg_uri[0] != 0; }

void mqtt_manager_get_info(mqtt_info_t *out)
{
    xSemaphoreTake(lock, portMAX_DELAY);
    snprintf(out->uri, sizeof(out->uri), "%s", cfg_uri);
    snprintf(out->user, sizeof(out->user), "%s", cfg_user);
    out->has_pass = cfg_pass[0] != 0;
    out->connected = connected;
    snprintf(out->device_id, sizeof(out->device_id), "%s", dev_id);
    snprintf(out->error, sizeof(out->error), "%s", last_error);
    xSemaphoreGive(lock);
}

// ---------------------------------------------------------------------------
// Discovery di Home Assistant
// ---------------------------------------------------------------------------
static char topic_buf[160];
static char payload_buf[1024];

// Blocco "device" comune: HA raggruppa tutte le entità in un dispositivo, con il link alla pagina web
static void device_block(char *out, size_t size)
{
    wifi_setup_info_t w;
    wifi_get_setup_info(&w);
    snprintf(out, size,
             "\"dev\":{\"ids\":[\"%s\"],\"name\":\"" DEVICE_NAME "\",\"mf\":\"KinCony\",\"mdl\":\"KC868-A6\","
             "\"sw\":\"EMS\"%s%s%s},\"avty_t\":\"%s\"",
             dev_id, w.sta_connected ? ",\"cu\":\"http://" : "", w.sta_connected ? w.ip : "",
             w.sta_connected ? "\"" : "", status_topic);
}

// Pubblica (payload != NULL) o cancella (payload NULL) la configurazione di un'entità
static void discovery(const char *component, const char *object, const char *fields)
{
    snprintf(topic_buf, sizeof(topic_buf), "homeassistant/%s/%s/%s/config", component, dev_id, object);
    if (!fields) {
        pub(topic_buf, "", true);   // payload vuoto = HA toglie l'entità
        return;
    }
    char dev[256];
    device_block(dev, sizeof(dev));
    snprintf(payload_buf, sizeof(payload_buf), "{\"uniq_id\":\"%s_%s\",%s,%s}", dev_id, object, fields, dev);
    pub(topic_buf, payload_buf, true);
}

typedef struct {
    const char *key, *name, *unit, *device_class, *state_class;
} sensor_def_t;

static const sensor_def_t sensors[] = {
    { "grid_power",      TR("Potenza rete", "Grid power"),      "W",   "power",   "measurement" },
    { "pv_power",        TR("Potenza FV", "PV power"),        "W",   "power",   "measurement" },
    { "house_power",     TR("Consumo casa", "House load"),      "W",   "power",   "measurement" },
    { "voltage",         TR("Tensione rete", "Grid voltage"),     "V",   "voltage", "measurement" },
    { "grid_import_kwh", TR("Energia prelevata", "Energy imported"), "kWh", "energy",  "total_increasing" },
    { "grid_export_kwh", TR("Energia immessa", "Energy exported"),   "kWh", "energy",  "total_increasing" },
    { "pv_kwh",          TR("Energia prodotta", "Energy produced"),  "kWh", "energy",  "total_increasing" },
};
#define SENSOR_COUNT (int)(sizeof(sensors) / sizeof(sensors[0]))

static void announce_fixed(void)
{
    char f[512];
    for (int i = 0; i < SENSOR_COUNT; i++) {
        const sensor_def_t *s = &sensors[i];
        snprintf(f, sizeof(f),
                 "\"name\":\"%s\",\"stat_t\":\"%s/sensor/%s\",\"unit_of_meas\":\"%s\",\"dev_cla\":\"%s\",\"stat_cla\":\"%s\"",
                 s->name, base, s->key, s->unit, s->device_class, s->state_class);
        discovery("sensor", s->key, f);
    }

    snprintf(f, sizeof(f), "\"name\":\"" TR("Stato", "State") "\",\"stat_t\":\"%s/ctrl\",\"val_tpl\":\"{{ value_json.status }}\","
             "\"ic\":\"mdi:state-machine\"", base);
    discovery("sensor", "status", f);
    snprintf(f, sizeof(f), "\"name\":\"" TR("Ultimo evento", "Last event") "\",\"stat_t\":\"%s/ctrl\",\"val_tpl\":\"{{ value_json.event }}\","
             "\"ic\":\"mdi:message-text-outline\"", base);
    discovery("sensor", "event", f);
    snprintf(f, sizeof(f), "\"name\":\"" TR("Distacco", "Load shedding") "\",\"stat_t\":\"%s/ctrl\",\"dev_cla\":\"problem\","
             "\"val_tpl\":\"{{ 'ON' if value_json.shedding else 'OFF' }}\"", base);
    discovery("binary_sensor", "shedding", f);
    snprintf(f, sizeof(f), "\"name\":\"" TR("Problema misure", "Meter problem") "\",\"stat_t\":\"%s/ctrl\",\"dev_cla\":\"problem\","
             "\"val_tpl\":\"{{ 'OFF' if value_json.measure else 'ON' }}\"", base);
    discovery("binary_sensor", "measure", f);

    snprintf(f, sizeof(f), "\"name\":\"" TR("Ultimo blackout", "Last power outage") "\",\"stat_t\":\"%s/power\","
             "\"dev_cla\":\"timestamp\",\"val_tpl\":\"{{ value_json.start }}\",\"ic\":\"mdi:transmission-tower-off\"", base);
    discovery("sensor", "outage_start", f);
    snprintf(f, sizeof(f), "\"name\":\"" TR("Fine ultimo blackout", "Last outage end") "\",\"stat_t\":\"%s/power\","
             "\"dev_cla\":\"timestamp\",\"val_tpl\":\"{{ value_json.end }}\",\"ic\":\"mdi:transmission-tower\"", base);
    discovery("sensor", "outage_end", f);
    snprintf(f, sizeof(f), "\"name\":\"" TR("Durata ultimo blackout", "Last outage duration") "\",\"stat_t\":\"%s/power\","
             "\"dev_cla\":\"duration\",\"unit_of_meas\":\"s\",\"val_tpl\":\"{{ value_json.duration_s }}\"", base);
    discovery("sensor", "outage_duration", f);
    snprintf(f, sizeof(f), "\"name\":\"" TR("Blackout registrati", "Recorded outages") "\",\"stat_t\":\"%s/power\","
             "\"val_tpl\":\"{{ value_json.count }}\",\"ic\":\"mdi:counter\",\"ent_cat\":\"diagnostic\"", base);
    discovery("sensor", "outage_count", f);
    snprintf(f, sizeof(f), "\"name\":\"Display\",\"stat_t\":\"%s/display\",\"cmd_t\":\"%s/display/set\","
             "\"ic\":\"mdi:monitor\",\"ent_cat\":\"config\"", base, base);
    discovery("switch", "display", f);

    // Parametri come numeri modificabili (il verso dei misuratori resta solo nella pagina web)
    for (int i = 0; i < settings_param_count; i++) {
        const settings_param_t *p = &settings_params[i];
        if (p->sign) continue;
        char obj[32];
        snprintf(obj, sizeof(obj), "p_%s", p->key);
        snprintf(f, sizeof(f),
                 "\"name\":\"%s\",\"stat_t\":\"%s/params\",\"val_tpl\":\"{{ value_json.%s }}\","
                 "\"cmd_t\":\"%s/param/%s/set\",\"min\":%d,\"max\":%d,\"step\":1,\"mode\":\"box\","
                 "\"unit_of_meas\":\"%s\",\"ent_cat\":\"config\"",
                 p->name, base, p->key, base, p->key, p->min, p->max, p->unit);
        discovery("number", obj, f);
    }
}

// Entità di una presa: pubblicate se usata, cancellate se non usata
static void announce_load(int i, const settings_t *s)
{
    const load_cfg_t *c = &s->load[i];
    char obj[24], name[64], f[512];
    json_str(name, sizeof(name), c->name);
    name[strlen(name) - 1] = 0;   // senza la virgoletta finale: si aggiunge il resto del nome
    const bool on = c->enabled;
    int n = i + 1;

    snprintf(obj, sizeof(obj), "load%d_mode", n);
    snprintf(f, sizeof(f), "\"name\":%s " TR("modalità", "mode") "\",\"stat_t\":\"%s/load/%d\",\"val_tpl\":\"{{ value_json.mode }}\","
             "\"cmd_t\":\"%s/load/%d/mode/set\",\"ops\":[\"AUTO\",\"OFF\",\"ON\"],\"ic\":\"mdi:tune-variant\"",
             name, base, n, base, n);
    discovery("select", obj, on ? f : NULL);

    snprintf(obj, sizeof(obj), "load%d_on", n);
    snprintf(f, sizeof(f), "\"name\":%s\",\"stat_t\":\"%s/load/%d\",\"dev_cla\":\"power\","
             "\"val_tpl\":\"{{ 'ON' if value_json.on else 'OFF' }}\"", name, base, n);
    discovery("binary_sensor", obj, on ? f : NULL);

    snprintf(obj, sizeof(obj), "load%d_state", n);
    snprintf(f, sizeof(f), "\"name\":%s " TR("stato", "state") "\",\"stat_t\":\"%s/load/%d\",\"val_tpl\":\"{{ value_json.state }}\","
             "\"ic\":\"mdi:information-outline\"", name, base, n);
    discovery("sensor", obj, on ? f : NULL);

    snprintf(obj, sizeof(obj), "load%d_power", n);
    snprintf(f, sizeof(f), "\"name\":%s " TR("potenza misurata", "measured power") "\",\"stat_t\":\"%s/load/%d\",\"unit_of_meas\":\"W\","
             "\"dev_cla\":\"power\",\"val_tpl\":\"{{ value_json.power }}\"", name, base, n);
    discovery("sensor", obj, on ? f : NULL);

    snprintf(obj, sizeof(obj), "load%d_forget", n);
    snprintf(f, sizeof(f), "\"name\":%s " TR("rimisura", "re-measure") "\",\"cmd_t\":\"%s/load/%d/forget\",\"pl_prs\":\"PRESS\","
             "\"ic\":\"mdi:refresh\"", name, base, n);
    discovery("button", obj, on ? f : NULL);
}

// ---------------------------------------------------------------------------
// Comandi da Home Assistant
// ---------------------------------------------------------------------------
static void handle_command(const char *topic, int topic_len, const char *data, int data_len)
{
    char t[128], d[24];
    if (topic_len >= (int)sizeof(t) || data_len >= (int)sizeof(d)) return;
    memcpy(t, topic, topic_len);
    t[topic_len] = 0;
    memcpy(d, data, data_len);
    d[data_len] = 0;

    size_t bl = strlen(base);
    if (strncmp(t, base, bl) != 0 || t[bl] != '/') return;
    const char *r = t + bl + 1;
    int n;
    char what[24];

    if (sscanf(r, "load/%d/%23s", &n, what) == 2 && n >= 1 && n <= LOAD_COUNT) {
        if (strcmp(what, "mode/set") == 0) {
            int mode = strcasecmp(d, "AUTO") == 0 ? LOAD_MODE_AUTO : strcasecmp(d, "OFF") == 0 ? LOAD_MODE_OFF
                     : strcasecmp(d, "ON") == 0 ? LOAD_MODE_ON : -1;
            if (mode < 0) { ESP_LOGW(TAG, "Modalità non valida: %s", d); return; }
            settings_t s;
            settings_get(&s);
            s.load[n - 1].mode = (uint8_t)mode;
            settings_set(&s);
            ESP_LOGI(TAG, "Presa %d: modalità %s da MQTT", n, d);
        } else if (strcmp(what, "forget") == 0) {
            controller_forget_load(n - 1);
        }
        return;
    }
    if (strncmp(r, "param/", 6) == 0) {
        char key[24];
        const char *slash = strchr(r + 6, '/');
        if (!slash || strcmp(slash, "/set") != 0 || slash - (r + 6) >= (int)sizeof(key)) return;
        memcpy(key, r + 6, slash - (r + 6));
        key[slash - (r + 6)] = 0;
        int idx = settings_param_find(key);
        char *end;
        float v = strtof(d, &end);
        if (idx < 0 || end == d) return;
        settings_t s;
        settings_get(&s);
        if (settings_param_set(&s, idx, (int)lroundf(v))) {
            settings_set(&s);
            ESP_LOGI(TAG, "Parametro %s = %d da MQTT", key, (int)lroundf(v));
        } else {
            ESP_LOGW(TAG, "Parametro %s: valore %s fuori dai limiti", key, d);
        }
        return;
    }
    // Relè non usati dalle prese (solo se RELAY_COUNT > LOAD_COUNT)
    if (sscanf(r, "relay/%d/%23s", &n, what) == 2 && strcmp(what, "set") == 0
        && n > LOAD_COUNT && n <= RELAY_COUNT) {
        relay_set(n, strcasecmp(d, "ON") == 0 || strcmp(d, "1") == 0);
        return;
    }
    if (strcmp(r, "display/set") == 0) {
        if (strcasecmp(d, "ON") == 0) ui_display_set(true);
        else if (strcasecmp(d, "OFF") == 0) ui_display_set(false);
    }
}

// ---------------------------------------------------------------------------
// Eventi del client (task di esp-mqtt: niente lock qui)
// ---------------------------------------------------------------------------
static void mqtt_event_handler(void *arg, esp_event_base_t ev_base, int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = event_data;
    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED: {
        connected = true;
        last_error[0] = 0;
        ESP_LOGI(TAG, "Collegato al broker");
        esp_mqtt_client_publish(event->client, status_topic, "online", 0, 1, 1);
        const char *subs[] = { "load/+/mode/set", "load/+/forget", "param/+/set", "relay/+/set", "display/set" };
        for (size_t i = 0; i < sizeof(subs) / sizeof(subs[0]); i++) {
            char sub[80];
            snprintf(sub, sizeof(sub), "%s/%s", base, subs[i]);
            esp_mqtt_client_subscribe(event->client, sub, 1);
        }
        need_announce = true;   // discovery e stato li pubblica mqtt_manager_tick()
        break;
    }
    case MQTT_EVENT_DISCONNECTED:
        connected = false;
        ESP_LOGW(TAG, "Scollegato dal broker (riprova da solo)");
        break;
    case MQTT_EVENT_DATA:
        handle_command(event->topic, event->topic_len, event->data, event->data_len);
        break;
    case MQTT_EVENT_ERROR:
        if (event->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
            int code = event->error_handle->connect_return_code;
            snprintf(last_error, sizeof(last_error), "%s", code == MQTT_CONNECTION_REFUSE_BAD_USERNAME ||
                     code == MQTT_CONNECTION_REFUSE_NOT_AUTHORIZED ? TR("utente o password rifiutati", "user or password rejected") : TR("connessione rifiutata", "connection refused"));
        } else if (event->error_handle->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT) {
            snprintf(last_error, sizeof(last_error), TR("broker non raggiungibile", "broker unreachable"));
        }
        ESP_LOGW(TAG, "Errore MQTT: %s", last_error);
        break;
    default:
        break;
    }
}

// ---------------------------------------------------------------------------
// Avvio e configurazione
// ---------------------------------------------------------------------------

// (Ri)crea il client con la configurazione attuale. Chiamare con il lock preso.
static void restart_client(void)
{
    if (client) {
        esp_mqtt_client_destroy(client);   // ferma anche il task di esp-mqtt
        client = NULL;
    }
    connected = false;
    last_error[0] = 0;
    if (!cfg_uri[0]) {
        ESP_LOGI(TAG, "MQTT spento (nessun broker impostato)");
        return;
    }
    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = cfg_uri,
        .credentials.client_id = dev_id,
        .session.last_will = { .topic = status_topic, .msg = "offline", .qos = 1, .retain = 1 },
    };
    if (cfg_user[0]) {
        cfg.credentials.username = cfg_user;
        cfg.credentials.authentication.password = cfg_pass;
    }
    client = esp_mqtt_client_init(&cfg);
    if (!client) {
        snprintf(last_error, sizeof(last_error), TR("broker non valido", "invalid broker"));
        ESP_LOGE(TAG, "esp_mqtt_client_init fallita");
        return;
    }
    esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_mqtt_client_start(client);
    ESP_LOGI(TAG, "Client MQTT avviato verso %s", cfg_uri);
}

static void nvs_get(nvs_handle_t h, const char *key, char *out, size_t size)
{
    size_t len = size;
    if (nvs_get_str(h, key, out, &len) != ESP_OK) out[0] = 0;
}

esp_err_t mqtt_manager_init(const char *fallback_uri, const char *fallback_user, const char *fallback_pass)
{
    lock = xSemaphoreCreateMutex();
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(dev_id, sizeof(dev_id), "ems_%02x%02x%02x", mac[3], mac[4], mac[5]);
    snprintf(base, sizeof(base), "ems/%s", dev_id);
    snprintf(status_topic, sizeof(status_topic), "%s/status", base);

    // Broker salvato dalla pagina web; altrimenti quello di secrets.h
    nvs_handle_t h;
    bool saved = false;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        size_t len = 0;
        saved = nvs_get_str(h, "uri", NULL, &len) == ESP_OK;
        if (saved) {
            nvs_get(h, "uri", cfg_uri, sizeof(cfg_uri));
            nvs_get(h, "user", cfg_user, sizeof(cfg_user));
            nvs_get(h, "pass", cfg_pass, sizeof(cfg_pass));
        }
        nvs_close(h);
    }
    if (!saved) {
        snprintf(cfg_uri, sizeof(cfg_uri), "%s", fallback_uri ? fallback_uri : "");
        snprintf(cfg_user, sizeof(cfg_user), "%s", fallback_user ? fallback_user : "");
        snprintf(cfg_pass, sizeof(cfg_pass), "%s", fallback_pass ? fallback_pass : "");
    }
    ESP_LOGI(TAG, "Dispositivo %s, topic %s/...", dev_id, base);
    xSemaphoreTake(lock, portMAX_DELAY);
    restart_client();
    xSemaphoreGive(lock);
    return ESP_OK;
}

esp_err_t mqtt_manager_set_config(const char *uri, const char *user, const char *pass)
{
    nvs_handle_t h;
    esp_err_t r = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (r != ESP_OK) return r;
    xSemaphoreTake(lock, portMAX_DELAY);
    snprintf(cfg_uri, sizeof(cfg_uri), "%s", uri);
    snprintf(cfg_user, sizeof(cfg_user), "%s", user);
    if (pass) snprintf(cfg_pass, sizeof(cfg_pass), "%s", pass);
    r = nvs_set_str(h, "uri", cfg_uri);
    if (r == ESP_OK) r = nvs_set_str(h, "user", cfg_user);
    if (r == ESP_OK) r = nvs_set_str(h, "pass", cfg_pass);
    if (r == ESP_OK) r = nvs_commit(h);
    nvs_close(h);
    if (connected && client) {
        // si lascia il broker in modo pulito: "offline" subito, non dopo il timeout del LWT
        esp_mqtt_client_publish(client, status_topic, "offline", 0, 0, 1);   // QoS 0: scritto subito, prima di chiudere
    }
    restart_client();
    xSemaphoreGive(lock);
    return r;
}

// ---------------------------------------------------------------------------
// Pubblicazione periodica
// ---------------------------------------------------------------------------
static const char *load_state_text(const load_status_t *l)
{
    if (!l->enabled) return TR("non usata", "not used");
    if (l->probing) return TR("in prova", "testing");
    if (l->on && l->learn != LEARN_IDLE) return TR("in misura", "measuring");
    if (l->on) return TR("accesa", "on");
    if (l->idle) return TR("non assorbe", "not drawing");
    return TR("spenta", "off");
}

// Pubblica solo se il contenuto è cambiato (o ogni 5 minuti, per sicurezza)
static void pub_if_changed(const char *topic, const char *payload, char *last, size_t last_size, bool force)
{
    if (!force && strcmp(payload, last) == 0) return;
    pub(topic, payload, true);
    snprintf(last, last_size, "%s", payload);
}

void mqtt_manager_tick(void)
{
    static int cycle;
    static char last_load[LOAD_COUNT][160], last_ctrl[192], last_params[384];
    static char load_sig[LOAD_COUNT][LOAD_NAME_LEN + 4];
    cycle++;
    if (!connected) return;

    settings_t s;
    settings_get(&s);
    bool force = need_announce || cycle % 300 == 0;

    if (need_announce) {
        need_announce = false;
        announce_fixed();
        for (int i = 0; i < LOAD_COUNT; i++) {
            announce_load(i, &s);
            snprintf(load_sig[i], sizeof(load_sig[i]), "%d%s", s.load[i].enabled, s.load[i].name);
        }
        ESP_LOGI(TAG, "Discovery Home Assistant pubblicata");
    } else {
        for (int i = 0; i < LOAD_COUNT; i++) {   // presa abilitata, disabilitata o rinominata
            char sig[LOAD_NAME_LEN + 4];
            snprintf(sig, sizeof(sig), "%d%s", s.load[i].enabled, s.load[i].name);
            if (strcmp(sig, load_sig[i]) != 0) {
                announce_load(i, &s);
                strcpy(load_sig[i], sig);
                force = true;
            }
        }
    }

    // Controllo e prese
    controller_status_t *c = malloc(sizeof(controller_status_t));
    if (!c) return;
    controller_get(c);
    char t[80], buf[384], txt[160];

    // Misure ogni 5 s (solo valori validi: niente da pubblicare se manca la misura)
    if (cycle % 5 == 0 || force) {
        meter_data_t m;
        meter_get(&m);
        char v[24];
        struct { const char *key; float val; bool ok; const char *fmt; } vals[] = {
            { "grid_power",      m.grid_w,          c->measure_ok, "%.0f" },
            { "house_power",     m.house_w,         c->measure_ok, "%.0f" },
            { "voltage",         m.voltage,         c->measure_ok, "%.1f" },
            { "grid_import_kwh", m.grid_import_kwh, c->measure_ok, "%.3f" },
            { "grid_export_kwh", m.grid_export_kwh, c->measure_ok, "%.3f" },
            { "pv_power",        m.pv_w,            m.pv_ok,       "%.0f" },
            { "pv_kwh",          m.pv_kwh,          m.pv_ok,       "%.3f" },
        };
        for (size_t i = 0; i < sizeof(vals) / sizeof(vals[0]); i++) {
            if (!vals[i].ok || isnan(vals[i].val)) continue;
            snprintf(t, sizeof(t), "%s/sensor/%s", base, vals[i].key);
            snprintf(v, sizeof(v), vals[i].fmt, vals[i].val);
            pub(t, v, true);
        }
    }

    for (int i = 0; i < LOAD_COUNT; i++) {
        const load_status_t *l = &c->load[i];
        if (!s.load[i].enabled) continue;   // dalle impostazioni: il controllo si aggiorna un ciclo dopo
        static const char *modes[] = { "AUTO", "OFF", "ON" };
        snprintf(buf, sizeof(buf), "{\"mode\":\"%s\",\"on\":%d,\"state\":\"%s\",\"power\":%d}",
                 modes[l->mode <= 2 ? l->mode : 0], l->on, load_state_text(l), l->learned ? l->power_w : 0);
        snprintf(t, sizeof(t), "%s/load/%d", base, i + 1);
        pub_if_changed(t, buf, last_load[i], sizeof(last_load[i]), force);
    }

    char status[80];
    json_str(status, sizeof(status), c->status);
    json_str(txt, sizeof(txt), c->log_count ? c->log[0].msg : "");
    snprintf(buf, sizeof(buf), "{\"status\":%s,\"event\":%s,\"shedding\":%d,\"measure\":%d}",
             status, txt, c->shedding, c->measure_ok);
    snprintf(t, sizeof(t), "%s/ctrl", base);
    pub_if_changed(t, buf, last_ctrl, sizeof(last_ctrl), force);

    static char last_power[256], last_display[4];
    char pj[256];
    power_log_json_last(pj, sizeof(pj));
    snprintf(t, sizeof(t), "%s/power", base);
    pub_if_changed(t, pj, last_power, sizeof(last_power), force);
    snprintf(t, sizeof(t), "%s/display", base);
    pub_if_changed(t, ui_display_get() ? "ON" : "OFF", last_display, sizeof(last_display), force);
    free(c);

    size_t n = 0;
    n += snprintf(buf + n, sizeof(buf) - n, "{");
    for (int i = 0; i < settings_param_count && n < sizeof(buf); i++) {
        n += snprintf(buf + n, sizeof(buf) - n, "%s\"%s\":%d", i ? "," : "",
                      settings_params[i].key, settings_param_get(&s, i));
    }
    if (n < sizeof(buf)) snprintf(buf + n, sizeof(buf) - n, "}");
    snprintf(t, sizeof(t), "%s/params", base);
    pub_if_changed(t, buf, last_params, sizeof(last_params), force);
}
