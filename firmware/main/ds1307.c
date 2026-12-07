#include "ds1307.h"

uint8_t ds1307_bcd2bin(uint8_t v) { return (uint8_t)((v >> 4) * 10 + (v & 0x0F)); }
uint8_t ds1307_bin2bcd(uint8_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

int32_t ds1307_days_from_civil(int y, unsigned m, unsigned d)
{
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int32_t)doe - 719468;
}

void ds1307_civil_from_days(int32_t z, int *y, unsigned *m, unsigned *d)
{
    z += 719468;
    const int32_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = (int)yoe + era * 400 + (*m <= 2);
}

uint32_t ds1307_regs_to_epoch(const uint8_t r[7])
{
    if (r[0] & 0x80) return 0;                         /* CH: oscillatore fermo */
    unsigned sec = ds1307_bcd2bin(r[0] & 0x7F);
    unsigned min = ds1307_bcd2bin(r[1] & 0x7F);
    unsigned hour;
    if (r[2] & 0x40) {                                 /* modalita' 12 ore */
        hour = ds1307_bcd2bin(r[2] & 0x1F) % 12 + ((r[2] & 0x20) ? 12 : 0);
    } else {
        hour = ds1307_bcd2bin(r[2] & 0x3F);
    }
    unsigned day = ds1307_bcd2bin(r[4] & 0x3F);
    unsigned mon = ds1307_bcd2bin(r[5] & 0x1F);
    unsigned year = 2000 + ds1307_bcd2bin(r[6]);
    if (sec > 59 || min > 59 || hour > 23 || day < 1 || day > 31 || mon < 1 || mon > 12) return 0;
    int32_t days = ds1307_days_from_civil((int)year, mon, day);
    return (uint32_t)days * 86400u + hour * 3600u + min * 60u + sec;
}

void ds1307_epoch_to_regs(uint32_t epoch, uint8_t r[7])
{
    int32_t days = (int32_t)(epoch / 86400u);
    uint32_t rem = epoch % 86400u;
    int y; unsigned m, d;
    ds1307_civil_from_days(days, &y, &m, &d);
    r[0] = ds1307_bin2bcd((uint8_t)(rem % 60));        /* CH = 0: orologio in marcia */
    r[1] = ds1307_bin2bcd((uint8_t)((rem / 60) % 60));
    r[2] = ds1307_bin2bcd((uint8_t)(rem / 3600));      /* 24 ore */
    r[3] = (uint8_t)(((days + 4) % 7) + 1);            /* 1970-01-01 era giovedi': 1 = domenica */
    r[4] = ds1307_bin2bcd((uint8_t)d);
    r[5] = ds1307_bin2bcd((uint8_t)m);
    r[6] = ds1307_bin2bcd((uint8_t)(y - 2000));
}

/* ================================================================== */
#ifdef ESP_PLATFORM
#include "config.h"
#include "driver/i2c.h"
#include "freertos/FreeRTOS.h"
#include <string.h>

#define TIMEOUT pdMS_TO_TICKS(50)

static bool rd(uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_write_read_device(I2C_MASTER_PORT, DS1307_ADDR, &reg, 1, buf, len, TIMEOUT) == ESP_OK;
}

static bool wr(uint8_t reg, const uint8_t *buf, size_t len)
{
    uint8_t tmp[1 + DS1307_RAM_SIZE];
    if (len > DS1307_RAM_SIZE) return false;
    tmp[0] = reg;
    memcpy(tmp + 1, buf, len);
    return i2c_master_write_to_device(I2C_MASTER_PORT, DS1307_ADDR, tmp, len + 1, TIMEOUT) == ESP_OK;
}

ds1307_state_t ds1307_read(uint32_t *epoch)
{
    uint8_t r[7];
    *epoch = 0;
    if (!rd(0x00, r, sizeof r)) return DS1307_ABSENT;
    if (r[0] & 0x80) return DS1307_STOPPED;
    *epoch = ds1307_regs_to_epoch(r);
    return *epoch ? DS1307_RUNNING : DS1307_STOPPED;
}

bool ds1307_write(uint32_t epoch)
{
    uint8_t r[7];
    ds1307_epoch_to_regs(epoch, r);
    return wr(0x00, r, sizeof r);
}

bool ds1307_ram_read(uint8_t offset, uint8_t *buf, uint8_t len)
{
    if (offset + len > DS1307_RAM_SIZE) return false;
    return rd((uint8_t)(0x08 + offset), buf, len);
}

bool ds1307_ram_write(uint8_t offset, const uint8_t *buf, uint8_t len)
{
    if (offset + len > DS1307_RAM_SIZE) return false;
    return wr((uint8_t)(0x08 + offset), buf, len);
}
#endif
