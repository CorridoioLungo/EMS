#pragma once

/*
 * webserver.h - Server web della scheda: pagina principale, configurazione WiFi e API JSON.
 */

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t webserver_start(void);

#ifdef __cplusplus
}
#endif