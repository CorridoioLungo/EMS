/*
 * mqtt_manager.c - Client MQTT e integrazione con Home Assistant (vedi mqtt_manager.h).
 *
 * Topic (base ems/<id>, id ricavato dal MAC, es. ems_1a2b3c):
 *   status                      online / offline (LWT)
 *   sensor/<nome>               misure: grid_power, pv_power, house_power, voltage, energie
 *   ctrl                        JSON: stato del controllo, ultimo evento, distacco, misure
 *   load/<n>                    JSON per presa: modalità, accesa, stato, potenza misurata,
 *                               usata, nascosta, nome, priorità (tutte e 6, anche non usate)
 *   load/<n>/mode/set           comando: AUTO / OFF / ON
 *   load/<n>/forget             comando: rimisura la presa
 *   load/<n>/enabled/set        comando: ON / OFF (presa usata)
 *   load/<n>/hidden/set         comando: ON / OFF (nascosta nella plancia di HA; solo per HA)
 *   load/<n>/name/set           comando: nuovo nome (max 19 byte)
 *   load/<n>/priority/set       comando: 1..6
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
static volatile uint8_t hidden_mask;           // prese nascoste nella plancia di HA (bit 0 = presa 1)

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

// id: entity_id fisso alla prima comparsa in HA, uguale in italiano e in inglese (la plancia lo usa)
typedef struct {
    const char *key, *name, *unit, *device_class, *state_class, *id;
} sensor_def_t;

static const sensor_def_t sensors[] = {
    { "grid_power",      TR("Potenza rete", "Grid power"),      "W",   "power",   "measurement", "potenza_rete" },
    { "pv_power",        TR("Potenza FV", "PV power"),        "W",   "power",   "measurement", "potenza_fv" },
    { "house_power",     TR("Consumo casa", "House load"),      "W",   "power",   "measurement", "consumo_casa" },
    { "voltage",         TR("Tensione rete", "Grid voltage"),     "V",   "voltage", "measurement", "tensione_rete" },
    { "grid_import_kwh", TR("Energia prelevata", "Energy imported"), "kWh", "energy",  "total_increasing", "energia_prelevata" },
    { "grid_export_kwh", TR("Energia immessa", "Energy exported"),   "kWh", "energy",  "total_increasing", "energia_immessa" },
    { "pv_kwh",          TR("Energia prodotta", "Energy produced"),  "kWh", "energy",  "total_increasing", "energia_prodotta" },
};
#define SENSOR_COUNT (int)(sizeof(sensors) / sizeof(sensors[0]))

static void announce_fixed(void)
{
    char f[512];
    for (int i = 0; i < SENSOR_COUNT; i++) {
        const sensor_def_t *s = &sensors[i];
        snprintf(f, sizeof(f),
                 "\"name\":\"%s\",\"stat_t\":\"%s/sensor/%s\",\"unit_of_meas\":\"%s\",\"dev_cla\":\"%s\",\"stat_cla\":\"%s\","
                 "\"default_entity_id\":\"sensor.ems_kc868_a6_%s\"",
                 s->name, base, s->key, s->unit, s->device_class, s->state_class, s->id);
        discovery("sensor", s->key, f);
    }

    snprintf(f, sizeof(f), "\"name\":\"" TR("Stato", "State") "\",\"stat_t\":\"%s/ctrl\",\"val_tpl\":\"{{ value_json.status }}\","
             "\"ic\":\"mdi:state-machine\",\"default_entity_id\":\"sensor.ems_kc868_a6_stato\"", base);
    discovery("sensor", "status", f);
    snprintf(f, sizeof(f), "\"name\":\"" TR("Ultimo evento", "Last event") "\",\"stat_t\":\"%s/ctrl\",\"val_tpl\":\"{{ value_json.event }}\","
             "\"ic\":\"mdi:message-text-outline\",\"default_entity_id\":\"sensor.ems_kc868_a6_ultimo_evento\"", base);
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

// Entità di una presa: sempre tutte e 6, anche non usate (si attivano da HA con "usata").
// default_entity_id fisso: gli ID restano gli stessi anche quando la presa cambia nome.
static void announce_load(int i, const settings_t *s)
{
    const load_cfg_t *c = &s->load[i];
    char obj[32], name[64], f[640];
    json_str(name, sizeof(name), c->name);
    name[strlen(name) - 1] = 0;   // senza la virgoletta finale: si aggiunge il resto del nome
    int n = i + 1;

// entity_id = quello che Home Assistant dà alla versione ESPHome (esphome/, nomi in italiano):
// una sola plancia "Prese" per i due firmware. unique_id invariato (load<n>_<suffix>).
#define LOAD_ENTITY(component, suffix, id, fmt, ...) do { \
        snprintf(obj, sizeof(obj), "load%d_%s", n, suffix); \
        snprintf(f, sizeof(f), fmt ",\"default_entity_id\":\"" component ".ems_kc868_a6_presa_%d_" id "\"", __VA_ARGS__, n); \
        discovery(component, obj, f); \
    } while (0)

    LOAD_ENTITY("select", "mode", "modalita", "\"name\":%s " TR("modalità", "mode") "\",\"stat_t\":\"%s/load/%d\",\"val_tpl\":\"{{ value_json.mode }}\","
                "\"cmd_t\":\"%s/load/%d/mode/set\",\"ops\":[\"AUTO\",\"OFF\",\"ON\"],\"ic\":\"mdi:tune-variant\"",
                name, base, n, base, n);
    LOAD_ENTITY("binary_sensor", "on", "accesa", "\"name\":%s " TR("accesa", "on") "\",\"stat_t\":\"%s/load/%d\",\"dev_cla\":\"power\","
                "\"val_tpl\":\"{{ 'ON' if value_json.on else 'OFF' }}\"", name, base, n);
    LOAD_ENTITY("sensor", "state", "stato", "\"name\":%s " TR("stato", "state") "\",\"stat_t\":\"%s/load/%d\",\"val_tpl\":\"{{ value_json.state }}\","
                "\"ic\":\"mdi:information-outline\"", name, base, n);
    LOAD_ENTITY("sensor", "power", "potenza", "\"name\":%s " TR("potenza", "power") "\",\"stat_t\":\"%s/load/%d\",\"unit_of_meas\":\"W\","
                "\"dev_cla\":\"power\",\"stat_cla\":\"measurement\",\"val_tpl\":\"{{ value_json.power }}\"", name, base, n);
    LOAD_ENTITY("sensor", "wait", "pronta_tra", "\"name\":%s " TR("pronta tra", "ready in") "\",\"stat_t\":\"%s/load/%d\",\"unit_of_meas\":\"min\","
                "\"dev_cla\":\"duration\",\"val_tpl\":\"{{ value_json.wait }}\",\"ic\":\"mdi:timer-sand\"", name, base, n);
    LOAD_ENTITY("button", "remeasure", "rimisura", "\"name\":%s " TR("rimisura", "re-measure") "\",\"cmd_t\":\"%s/load/%d/forget\",\"pl_prs\":\"PRESS\","
                "\"ic\":\"mdi:refresh\"", name, base, n);
    LOAD_ENTITY("switch", "used", "usata", "\"name\":%s " TR("usata", "used") "\",\"stat_t\":\"%s/load/%d\",\"val_tpl\":\"{{ 'ON' if value_json.enabled else 'OFF' }}\","
                "\"cmd_t\":\"%s/load/%d/enabled/set\",\"ent_cat\":\"config\",\"ic\":\"mdi:power-socket-eu\"", name, base, n, base, n);
    LOAD_ENTITY("switch", "hidden", "nascosta", "\"name\":%s " TR("nascosta", "hidden") "\",\"stat_t\":\"%s/load/%d\",\"val_tpl\":\"{{ 'ON' if value_json.hidden else 'OFF' }}\","
                "\"cmd_t\":\"%s/load/%d/hidden/set\",\"ent_cat\":\"config\",\"ic\":\"mdi:eye-off-outline\"", name, base, n, base, n);
    LOAD_ENTITY("text", "name", "nome", "\"name\":%s " TR("nome", "name") "\",\"stat_t\":\"%s/load/%d\",\"val_tpl\":\"{{ value_json.name }}\","
                "\"cmd_t\":\"%s/load/%d/name/set\",\"min\":1,\"max\":%d,\"ent_cat\":\"config\",\"ic\":\"mdi:rename\"",
                name, base, n, base, n, LOAD_NAME_LEN - 1);
    LOAD_ENTITY("number", "priority", "priorita", "\"name\":%s " TR("priorità", "priority") "\",\"stat_t\":\"%s/load/%d\",\"val_tpl\":\"{{ value_json.priority }}\","
                "\"cmd_t\":\"%s/load/%d/priority/set\",\"min\":1,\"max\":%d,\"step\":1,\"mode\":\"box\",\"ent_cat\":\"config\","
                "\"ic\":\"mdi:sort-numeric-ascending\"", name, base, n, base, n, LOAD_COUNT);
#undef LOAD_ENTITY
}

// Nome dato da HA: caratteri sicuri, al massimo LOAD_NAME_LEN-1 byte senza spezzare l'UTF-8
static bool clean_name(const char *in, char *out, size_t size)
{
    size_t n = 0;
    for (const char *p = in; *p && n < size - 1; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 0x20 || c == '"' || c == '\\' || c == '<' || c == '>' || c == '&') c = ' ';
        out[n++] = (char)c;
    }
    size_t start = n;
    while (start > 0 && ((unsigned char)out[start - 1] & 0xC0) == 0x80) start--;
    if (start > 0 && ((unsigned char)out[start - 1] & 0x80)) {
        unsigned char lead = (unsigned char)out[start - 1];
        size_t need = (lead & 0xE0) == 0xC0 ? 2 : (lead & 0xF0) == 0xE0 ? 3 : (lead & 0xF8) == 0xF0 ? 4 : 1;
        if (n - (start - 1) < need) n = start - 1;
    }
    out[n] = 0;
    while (n > 0 && out[n - 1] == ' ') out[--n] = 0;
    size_t lead = 0;
    while (out[lead] == ' ') lead++;
    if (lead) memmove(out, out + lead, n - lead + 1);
    return out[0] != 0;
}

static void save_hidden(uint8_t mask)
{
    hidden_mask = mask;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_u8(h, "hide", mask);
    nvs_commit(h);
    nvs_close(h);
}

// ---------------------------------------------------------------------------
// Comandi da Home Assistant
// ---------------------------------------------------------------------------
static void handle_command(const char *topic, int topic_len, const char *data, int data_len)
{
    char t[128], d[64];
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
        } else if (strcmp(what, "enabled/set") == 0 || strcmp(what, "priority/set") == 0
                   || strcmp(what, "name/set") == 0) {
            settings_t s;
            settings_get(&s);
            load_cfg_t *c = &s.load[n - 1];
            if (what[0] == 'e') {
                c->enabled = strcasecmp(d, "ON") == 0;
                ESP_LOGI(TAG, "Presa %d: %s da MQTT", n, c->enabled ? "usata" : "non usata");
            } else if (what[0] == 'p') {
                int p = atoi(d);
                if (p < 1 || p > LOAD_COUNT) { ESP_LOGW(TAG, "Priorità non valida: %s", d); return; }
                c->priority = (uint8_t)p;
                ESP_LOGI(TAG, "Presa %d: priorità %d da MQTT", n, p);
            } else {
                char name[LOAD_NAME_LEN];
                if (!clean_name(d, name, sizeof(name))) return;
                strcpy(c->name, name);
                ESP_LOGI(TAG, "Presa %d: nuovo nome da MQTT", n);
            }
            settings_set(&s);
        } else if (strcmp(what, "hidden/set") == 0) {
            uint8_t bit = 1u << (n - 1);
            save_hidden(strcasecmp(d, "ON") == 0 ? (hidden_mask | bit) : (hidden_mask & ~bit));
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
        const char *subs[] = { "load/+/mode/set", "load/+/forget", "load/+/enabled/set", "load/+/hidden/set",
                               "load/+/name/set", "load/+/priority/set", "param/+/set", "relay/+/set", "display/set" };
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
        uint8_t mask = 0;
        if (nvs_get_u8(h, "hide", &mask) == ESP_OK) hidden_mask = mask;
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
static const char *load_state_text(const load_status_t *l, char *buf, size_t n)
{
    if (!l->enabled) return TR("non usata", "not used");
    if (l->probing) return TR("in prova", "testing");
    if (l->on && l->learn != LEARN_IDLE) return TR("in misura", "measuring");
    if (l->on) return TR("accesa", "on");
    if (l->idle) return TR("non assorbe", "not drawing");
    // minimo spento: in minuti (arrotondati per eccesso), così il testo cambia una volta al minuto
    if (l->wait_on_s >= 60) {
        snprintf(buf, n, TR("spenta, pronta tra %d min", "off, ready in %d min"), (l->wait_on_s + 59) / 60);
        return buf;
    }
    if (l->wait_on_s > 0) return TR("spenta, pronta tra meno di 1 min", "off, ready in under 1 min");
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
    static char last_load[LOAD_COUNT][256], last_ctrl[192], last_params[384];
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
            snprintf(load_sig[i], sizeof(load_sig[i]), "%s", s.load[i].name);
        }
        ESP_LOGI(TAG, "Discovery Home Assistant pubblicata");
    } else {
        for (int i = 0; i < LOAD_COUNT; i++) {   // presa rinominata: nomi delle entità da aggiornare
            char sig[LOAD_NAME_LEN + 4];
            snprintf(sig, sizeof(sig), "%s", s.load[i].name);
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

    // Misure ogni 5 s. Se manca la misura: potenze e tensione diventano "None" (in HA "sconosciuto",
    // non l'ultimo valore rimasto); le energie restano all'ultimo valore, sono contatori.
    if (cycle % 5 == 0 || force) {
        meter_data_t m;
        meter_get(&m);
        char v[24];
        struct { const char *key; float val; bool ok; const char *fmt; bool counter; } vals[] = {
            { "grid_power",      m.grid_w,          c->measure_ok, "%.0f", false },
            { "house_power",     m.house_w,         c->measure_ok, "%.0f", false },
            { "voltage",         m.voltage,         c->measure_ok, "%.1f", false },
            { "grid_import_kwh", m.grid_import_kwh, c->measure_ok, "%.3f", true },
            { "grid_export_kwh", m.grid_export_kwh, c->measure_ok, "%.3f", true },
            { "pv_power",        m.pv_w,            m.pv_ok,       "%.0f", false },
            { "pv_kwh",          m.pv_kwh,          m.pv_ok,       "%.3f", true },
        };
        for (size_t i = 0; i < sizeof(vals) / sizeof(vals[0]); i++) {
            bool missing = !vals[i].ok || isnan(vals[i].val);
            if (missing && vals[i].counter) continue;
            if (strcmp(vals[i].key, "voltage") == 0) {
                // tensione: una volta al minuto, prima solo se compare, sparisce o cambia di almeno 3 V
                static float last_v = NAN;
                float now_v = missing ? NAN : vals[i].val;
                bool jump = isnan(now_v) != isnan(last_v) || fabsf(now_v - last_v) >= 3.0f;
                if (!force && !jump && cycle % 60 != 0) continue;
                last_v = now_v;
            }
            snprintf(t, sizeof(t), "%s/sensor/%s", base, vals[i].key);
            if (missing) snprintf(v, sizeof(v), "None");
            else snprintf(v, sizeof(v), vals[i].fmt, vals[i].val);
            pub(t, v, true);
        }
    }

    for (int i = 0; i < LOAD_COUNT; i++) {
        const load_status_t *l = &c->load[i];
        const load_cfg_t *lc = &s.load[i];   // usata, nome, priorità dalle impostazioni: il controllo li vede un ciclo dopo
        static const char *modes[] = { "AUTO", "OFF", "ON" };
        char lname[48], st[48];
        json_str(lname, sizeof(lname), lc->name);
        snprintf(buf, sizeof(buf), "{\"mode\":\"%s\",\"on\":%d,\"state\":\"%s\",\"power\":%d,"
                 "\"enabled\":%d,\"hidden\":%d,\"name\":%s,\"priority\":%d,\"wait\":%d}",
                 modes[l->mode <= 2 ? l->mode : 0], lc->enabled && l->on,
                 lc->enabled ? load_state_text(l, st, sizeof(st)) : TR("non usata", "not used"),
                 lc->enabled && l->learned ? l->power_w : 0,
                 lc->enabled, (hidden_mask >> i) & 1, lname, lc->priority, (l->wait_on_s + 59) / 60);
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
