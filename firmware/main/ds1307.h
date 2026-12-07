#pragma once

/*
 * ds1307.h - Orologio DS1307 della KC868-A6 (I2C 0x68, pila CR1220).
 *
 * L'ora si tiene in UTC (niente problemi con l'ora legale); la conversione in ora
 * locale la fa il sistema con la variabile TZ.
 * Oltre all'orologio il chip ha 56 byte di RAM alimentati dalla pila (0x08..0x3F):
 * si possono riscrivere senza limiti, a differenza della flash.
 */

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DS1307_ADDR     0x68
#define DS1307_RAM_SIZE 56

typedef enum {
    DS1307_ABSENT = 0,   /* non risponde sul bus (o pila assente con VBAT scollegato) */
    DS1307_STOPPED,      /* risponde ma l'oscillatore e' fermo: ora non valida */
    DS1307_RUNNING,      /* sta contando */
} ds1307_state_t;

/* ---- funzioni pure (usate anche nei test sul PC) ---- */
uint8_t  ds1307_bcd2bin(uint8_t v);
uint8_t  ds1307_bin2bcd(uint8_t v);
/* registri 0x00..0x06 <-> secondi dal 1970 (UTC). Ritorna 0 se i registri non sono validi. */
uint32_t ds1307_regs_to_epoch(const uint8_t r[7]);
void     ds1307_epoch_to_regs(uint32_t epoch, uint8_t r[7]);
/* giorni dal 1970-01-01 <-> data civile (algoritmo di H. Hinnant) */
int32_t  ds1307_days_from_civil(int y, unsigned m, unsigned d);
void     ds1307_civil_from_days(int32_t z, int *y, unsigned *m, unsigned *d);

#ifdef ESP_PLATFORM
/* Legge l'ora. *epoch = 0 se l'orologio e' fermo o i registri sono senza senso. */
ds1307_state_t ds1307_read(uint32_t *epoch);
/* Scrive l'ora e fa partire l'oscillatore (24 ore, UTC). */
bool ds1307_write(uint32_t epoch);
bool ds1307_ram_read(uint8_t offset, uint8_t *buf, uint8_t len);
bool ds1307_ram_write(uint8_t offset, const uint8_t *buf, uint8_t len);
#endif

#ifdef __cplusplus
}
#endif
