#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_wifi_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * WiFi con configurazione dal telefono.
 *
 * Rete di casa: quella salvata dalla pagina /wifi (NVS), altrimenti quella di secrets.h.
 * Modalità configurazione: la scheda accende una sua rete "EMS-xxxx" (password sul display)
 * e una pagina che si apre da sola sul telefono. Parte:
 *  - al primo avvio, se non c'è nessuna rete di casa;
 *  - se la rete di casa non risponde per 3 minuti;
 *  - tenendo premuto il tasto USER (IO0) per 5 s.
 * Il controllo delle prese continua a funzionare anche in configurazione.
 */

typedef enum {
    WIFI_SETUP_OFF = 0,       // rete della scheda spenta
    WIFI_SETUP_WAITING,       // rete della scheda accesa, in attesa di una rete di casa
    WIFI_SETUP_CONNECTING,    // sta provando la rete scelta dal telefono
    WIFI_SETUP_DONE,          // collegata: la rete della scheda si spegne tra poco
} wifi_setup_state_t;

typedef struct {
    wifi_setup_state_t state;
    bool has_credentials;     // c'è una rete di casa (NVS o secrets.h)
    bool sta_connected;       // collegata alla rete di casa con un IP
    char ip[16];              // IP sulla rete di casa
    char ssid[33];            // rete di casa attuale o in prova
    char ap_ssid[33];         // rete della scheda, es. EMS-1A2B (dal MAC)
    char ap_pass[17];         // password della rete della scheda
    char ap_ip[16];           // di solito 192.168.4.1
    int clients;              // telefoni collegati alla rete della scheda
    char error[48];           // ultimo errore di collegamento ("" nessuno)
} wifi_setup_info_t;

// Avvia il WiFi. fallback_*: rete di secrets.h, usata se non ne è stata salvata una.
// Richiede NVS già inizializzata (settings_init).
esp_err_t wifi_init_sta(const char *fallback_ssid, const char *fallback_pass);

void wifi_get_setup_info(wifi_setup_info_t *out);

// Salva la rete di casa e prova a collegarsi (anche fuori dalla configurazione)
esp_err_t wifi_set_credentials(const char *ssid, const char *pass);

// Accende la rete della scheda (come il tasto USER)
void wifi_start_setup(void);

// Reti visibili, la più forte per nome. Ritorna quante ne ha scritte in out.
int wifi_scan(wifi_ap_record_t *out, int max);

#ifdef __cplusplus
}
#endif
