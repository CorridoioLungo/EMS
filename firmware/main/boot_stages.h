#pragma once

/*
 * boot_stages.h - Collega le fasi reali dell'avvio all'animazione di accensione.
 */

#ifdef __cplusplus
extern "C" {
#endif

/* Avvia il task che segue le fasi dell'avvio (misure, Wi-Fi, MQTT) e le
   comunica all'animazione. Chiamare dopo wifi_init_sta() e mqtt_manager_init(). */
void boot_stages_start(void);

#ifdef __cplusplus
}
#endif
