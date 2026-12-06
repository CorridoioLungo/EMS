/*
 * mqtt_manager.c - Client MQTT: pubblica misure e stato dei relè, riceve i comandi ON/OFF.
 * Messaggio di stato "online"/"offline" con LWT. Vedi docs/it/FIRMWARE.md.
 */

#include "mqtt_manager.h"
#include "config.h"
#include "relay.h"
#include "esp_log.h"
#include "mqtt_client.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

static const char *TAG = "MQTT";
static esp_mqtt_client_handle_t client;
static volatile bool connected = false;
static char status_topic[64];

typedef struct {
    const char *key;          // nome nel topic ems/<id>/sensor/<key>
    const char *name;         // nome mostrato in Home Assistant
    const char *unit;
    const char *device_class;
    const char *state_class;
} sensor_def_t;

static const sensor_def_t sensors[] = {
    { "grid_power",       "Potenza rete",        "W",   "power",   "measurement" },
    { "pv_power",         "Potenza FV",          "W",   "power",   "measurement" },
    { "house_power",      "Consumo casa",        "W",   "power",   "measurement" },
    { "voltage",          "Tensione rete",       "V",   "voltage", "measurement" },
    { "grid_import_kwh",  "Energia prelevata",   "kWh", "energy",  "total_increasing" },
    { "grid_export_kwh",  "Energia immessa",     "kWh", "energy",  "total_increasing" },
    { "pv_kwh",           "Energia prodotta",    "kWh", "energy",  "total_increasing" },
};

bool mqtt_manager_connected(void)
{
    return connected;
}

esp_err_t mqtt_manager_publish(const char *topic, const char *payload, bool retain)
{
    if (!client || !connected) return ESP_ERR_INVALID_STATE;
    int id = esp_mqtt_client_publish(client, topic, payload, 0, 0, retain ? 1 : 0);
    return id < 0 ? ESP_FAIL : ESP_OK;
}

esp_err_t mqtt_manager_publish_relay_states(void)
{
    if (!connected) return ESP_ERR_INVALID_STATE;
    char topic[64];
    for (int i = 1; i <= RELAY_COUNT; i++) {
        snprintf(topic, sizeof(topic), "ems/%s/relay/%d/state", DEVICE_ID, i);
        mqtt_manager_publish(topic, relay_get(i) ? "ON" : "OFF", true);
    }
    return ESP_OK;
}

// Blocco "device" comune a tutte le entità, così HA le raggruppa in un dispositivo
#define DISCOVERY_DEVICE \
    "\"dev\":{\"ids\":[\"" DEVICE_ID "\"],\"name\":\"" DEVICE_NAME "\"," \
    "\"mf\":\"KinCony\",\"mdl\":\"KC868-A6\"}"

static void publish_discovery(void)
{
    static char topic[128];
    static char payload[512];

    for (size_t i = 0; i < sizeof(sensors) / sizeof(sensors[0]); i++) {
        const sensor_def_t *s = &sensors[i];
        snprintf(topic, sizeof(topic), "homeassistant/sensor/%s_%s/config", DEVICE_ID, s->key);
        snprintf(payload, sizeof(payload),
                 "{\"name\":\"%s\",\"uniq_id\":\"%s_%s\",\"stat_t\":\"ems/%s/sensor/%s\","
                 "\"unit_of_meas\":\"%s\",\"dev_cla\":\"%s\",\"stat_cla\":\"%s\","
                 "\"avty_t\":\"%s\"," DISCOVERY_DEVICE "}",
                 s->name, DEVICE_ID, s->key, DEVICE_ID, s->key,
                 s->unit, s->device_class, s->state_class, status_topic);
        mqtt_manager_publish(topic, payload, true);
    }

    // I relè delle prese sono gestiti dal controllo: in HA solo quelli liberi
    for (int r = LOAD_COUNT + 1; r <= RELAY_COUNT; r++) {
        snprintf(topic, sizeof(topic), "homeassistant/switch/%s_relay_%d/config", DEVICE_ID, r);
        snprintf(payload, sizeof(payload),
                 "{\"name\":\"Relè %d\",\"uniq_id\":\"%s_relay_%d\","
                 "\"cmd_t\":\"ems/%s/relay/%d/set\",\"stat_t\":\"ems/%s/relay/%d/state\","
                 "\"avty_t\":\"%s\"," DISCOVERY_DEVICE "}",
                 r, DEVICE_ID, r, DEVICE_ID, r, DEVICE_ID, r, status_topic);
        mqtt_manager_publish(topic, payload, true);
    }
    ESP_LOGI(TAG, "Discovery Home Assistant pubblicata");
}

// Gestisce ems/<id>/relay/<n>/set con payload ON / OFF
static void handle_command(const char *topic, int topic_len, const char *data, int data_len)
{
    char t[96];
    char d[8];
    if (topic_len >= (int)sizeof(t) || data_len >= (int)sizeof(d)) return;
    memcpy(t, topic, topic_len);
    t[topic_len] = 0;
    memcpy(d, data, data_len);
    d[data_len] = 0;

    char prefix[64];
    int plen = snprintf(prefix, sizeof(prefix), "ems/%s/relay/", DEVICE_ID);
    int id = 0;
    char tail[8];
    if (strncmp(t, prefix, plen) != 0 || sscanf(t + plen, "%d/%7s", &id, tail) != 2 || strcmp(tail, "set") != 0) {
        return;
    }

    if (id <= LOAD_COUNT) {
        ESP_LOGW(TAG, "Relè %d comanda una presa: usare la modalità dalla pagina web", id);
        return;
    }

    bool on;
    if (strcasecmp(d, "ON") == 0 || strcmp(d, "1") == 0) on = true;
    else if (strcasecmp(d, "OFF") == 0 || strcmp(d, "0") == 0) on = false;
    else {
        ESP_LOGW(TAG, "Comando relè %d non valido: '%s'", id, d);
        return;
    }

    if (relay_set(id, on) == ESP_OK) {
        char st[64];
        snprintf(st, sizeof(st), "ems/%s/relay/%d/state", DEVICE_ID, id);
        mqtt_manager_publish(st, on ? "ON" : "OFF", true);
    }
}

static void mqtt_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = event_data;
    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED: {
        connected = true;
        ESP_LOGI(TAG, "Connesso al broker");
        mqtt_manager_publish(status_topic, "online", true);
        char sub[64];
        snprintf(sub, sizeof(sub), "ems/%s/relay/+/set", DEVICE_ID);
        esp_mqtt_client_subscribe(client, sub, 1);
        publish_discovery();
        mqtt_manager_publish_relay_states();
        break;
    }
    case MQTT_EVENT_DISCONNECTED:
        connected = false;
        ESP_LOGW(TAG, "Disconnesso dal broker (riconnessione automatica)");
        break;
    case MQTT_EVENT_DATA:
        handle_command(event->topic, event->topic_len, event->data, event->data_len);
        break;
    case MQTT_EVENT_ERROR:
        ESP_LOGW(TAG, "Errore MQTT");
        break;
    default:
        break;
    }
}

esp_err_t mqtt_manager_init(const char *broker_uri)
{
    snprintf(status_topic, sizeof(status_topic), "ems/%s/status", DEVICE_ID);

    if (broker_uri == NULL || broker_uri[0] == '\0') {
        ESP_LOGI(TAG, "MQTT disattivato (MQTT_BROKER_URI vuoto in secrets.h)");
        return ESP_OK;
    }

    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = broker_uri,
        .credentials.client_id = DEVICE_ID,
        .session.last_will = {
            .topic = status_topic,
            .msg = "offline",
            .qos = 1,
            .retain = 1,
        },
    };
    if (MQTT_USERNAME[0]) {
        cfg.credentials.username = MQTT_USERNAME;
        cfg.credentials.authentication.password = MQTT_PASSWORD;
    }

    client = esp_mqtt_client_init(&cfg);
    if (!client) {
        ESP_LOGE(TAG, "esp_mqtt_client_init fallita");
        return ESP_FAIL;
    }
    esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_err_t r = esp_mqtt_client_start(client);
    ESP_LOGI(TAG, "Client MQTT avviato verso %s", broker_uri);
    return r;
}
