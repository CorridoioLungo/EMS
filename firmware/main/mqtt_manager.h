#pragma once

/*
 * mqtt_manager.h - Client MQTT opzionale (Home Assistant o altro broker). Se l'URI del broker è
 * vuoto il firmware funziona lo stesso, solo senza MQTT.
 */

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Topic usati (DEVICE_ID da config.h):
//   ems/<id>/status                 online / offline (LWT)
//   ems/<id>/sensor/<nome>          valori misurati
//   ems/<id>/relay/<n>/state        ON / OFF
//   ems/<id>/relay/<n>/set          comando ON / OFF (sottoscritto)
esp_err_t mqtt_manager_init(const char *broker_uri);
esp_err_t mqtt_manager_publish(const char *topic, const char *payload, bool retain);
esp_err_t mqtt_manager_publish_relay_states(void);
bool mqtt_manager_connected(void);

#ifdef __cplusplus
}
#endif
