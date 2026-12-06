#pragma once

/*
 * mqtt_manager.h - Client MQTT opzionale, pensato per Home Assistant.
 *
 * Il broker si imposta dalla pagina web (salvato in NVS); secrets.h serve solo come valore
 * iniziale. Broker vuoto = MQTT spento: il controllo delle prese funziona lo stesso.
 * Con il broker collegato la scheda pubblica la "discovery" di Home Assistant: misure,
 * stato del controllo, prese (modalità, stato, potenza, rimisura) e parametri compaiono
 * da soli come un dispositivo. Topic e entità sono descritti in docs/it/FIRMWARE.md.
 */

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char uri[128];          // es. mqtt://192.168.1.10 ("" = MQTT spento)
    char user[64];
    bool has_pass;          // la password non esce mai dalla scheda
    bool connected;
    char device_id[24];     // es. ems_1a2b3c: base dei topic ems/<device_id>/...
    char error[48];         // ultimo errore di collegamento ("" nessuno)
} mqtt_info_t;

// Avvia MQTT con il broker salvato; fallback_*: valori di secrets.h, usati finché non se ne
// salva uno dalla pagina web. Richiede NVS e WiFi già inizializzati.
esp_err_t mqtt_manager_init(const char *fallback_uri, const char *fallback_user, const char *fallback_pass);

// Salva un nuovo broker e si ricollega. pass = NULL: password invariata.
esp_err_t mqtt_manager_set_config(const char *uri, const char *user, const char *pass);

void mqtt_manager_get_info(mqtt_info_t *out);
bool mqtt_manager_configured(void);
bool mqtt_manager_connected(void);

// Da chiamare una volta al secondo: pubblica misure (ogni 5 s), stato di prese, controllo e
// parametri (quando cambiano) e aggiorna la discovery quando cambiano le prese usate.
void mqtt_manager_tick(void);

esp_err_t mqtt_manager_publish(const char *topic, const char *payload, bool retain);

#ifdef __cplusplus
}
#endif
