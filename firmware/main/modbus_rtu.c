/*
 * modbus_rtu.c - Implementazione del master Modbus RTU sulla UART2 (RS485 della KC868-A6, il
 * MAX13487 gira la direzione da solo). Una richiesta alla volta, protetta da mutex.
 */

#include "modbus_rtu.h"
#include <string.h>
#include "config.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "MODBUS";
static SemaphoreHandle_t lock;

#define RESPONSE_TIMEOUT_MS 300

static uint16_t crc16(const uint8_t *buf, size_t len)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= buf[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
        }
    }
    return crc;
}

static bool frame_ok(const uint8_t *buf, size_t len)
{
    uint16_t crc = crc16(buf, len - 2);
    return buf[len - 2] == (crc & 0xFF) && buf[len - 1] == (crc >> 8);
}

static void append_crc(uint8_t *buf, size_t len)
{
    uint16_t crc = crc16(buf, len);
    buf[len] = crc & 0xFF;
    buf[len + 1] = crc >> 8;
}

esp_err_t modbus_init(void)
{
    lock = xSemaphoreCreateMutex();
    const uart_config_t cfg = {
        .baud_rate = RS485_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(RS485_UART, 256, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(RS485_UART, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(RS485_UART, RS485_TX_IO, RS485_RX_IO, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    ESP_LOGI(TAG, "RS485 su UART%d (TX=IO%d RX=IO%d) a %d baud", RS485_UART, RS485_TX_IO, RS485_RX_IO, RS485_BAUD);
    return ESP_OK;
}

// Invia una richiesta e riceve una risposta di lunghezza attesa `resp_len`.
// Se il transceiver restituisce l'eco della richiesta, viene scartata.
static esp_err_t transact(const uint8_t *req, size_t req_len, uint8_t *resp, size_t resp_len)
{
    uint8_t buf[300];
    if (req_len + resp_len > sizeof(buf)) return ESP_ERR_INVALID_SIZE;

    xSemaphoreTake(lock, portMAX_DELAY);
    uart_flush_input(RS485_UART);
    uart_write_bytes(RS485_UART, req, req_len);
    uart_wait_tx_done(RS485_UART, pdMS_TO_TICKS(200));

    size_t got = 0;
    esp_err_t result = ESP_ERR_TIMEOUT;
    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(RESPONSE_TIMEOUT_MS + req_len * 5);
    while (xTaskGetTickCount() < deadline && got < sizeof(buf)) {
        int n = uart_read_bytes(RS485_UART, buf + got, sizeof(buf) - got, pdMS_TO_TICKS(10));
        if (n <= 0) continue;
        got += n;

        // Possibili inizi della risposta: subito, oppure dopo l'eco della richiesta
        size_t offsets[2] = { 0, req_len };
        bool done = false;
        for (int k = 0; k < 2 && !done; k++) {
            size_t off = offsets[k];
            if (off && (got < req_len || memcmp(buf, req, req_len) != 0)) continue;
            const uint8_t *r = buf + off;
            size_t avail = got - off;
            if (avail >= 5 && r[0] == req[0] && (r[1] & 0x80) && frame_ok(r, 5)) {
                ESP_LOGW(TAG, "Slave %d: eccezione Modbus %d", req[0], r[2]);
                result = ESP_ERR_NOT_SUPPORTED;
                done = true;
            } else if (avail >= resp_len && r[0] == req[0] && frame_ok(r, resp_len)) {
                memcpy(resp, r, resp_len);
                result = ESP_OK;
                done = true;
            }
        }
        if (done) break;
    }
    xSemaphoreGive(lock);
    return result;
}

esp_err_t modbus_read_input(uint8_t slave, uint16_t reg, uint16_t count, uint16_t *out)
{
    if (count == 0 || count > 60) return ESP_ERR_INVALID_ARG;
    uint8_t req[8] = { slave, 0x04, reg >> 8, reg & 0xFF, count >> 8, count & 0xFF };
    append_crc(req, 6);

    uint8_t resp[5 + 120];
    size_t resp_len = 5 + count * 2;
    esp_err_t r = transact(req, sizeof(req), resp, resp_len);
    if (r != ESP_OK) return r;
    if (resp[1] != 0x04 || resp[2] != count * 2) return ESP_ERR_INVALID_RESPONSE;
    for (int i = 0; i < count; i++) {
        out[i] = (uint16_t)(resp[3 + i * 2] << 8) | resp[4 + i * 2];
    }
    return ESP_OK;
}

esp_err_t modbus_write_float(uint8_t slave, uint16_t reg, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    uint8_t req[13] = {
        slave, 0x10, reg >> 8, reg & 0xFF, 0x00, 0x02, 0x04,
        bits >> 24, (bits >> 16) & 0xFF, (bits >> 8) & 0xFF, bits & 0xFF,
    };
    append_crc(req, 11);

    uint8_t resp[8];
    esp_err_t r = transact(req, sizeof(req), resp, sizeof(resp));
    if (r != ESP_OK) return r;
    return (resp[1] == 0x10) ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

float modbus_regs_to_float(const uint16_t *regs)
{
    uint32_t bits = ((uint32_t)regs[0] << 16) | regs[1];
    float f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}
