#ifndef DRIVER_MODBUS_RTU_H
#define DRIVER_MODBUS_RTU_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "usart.h"
#include "modbus_if.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct modbus_rtu_s {
    modbus_if_t iface;
    mb_reg_bank_t regs;
    usart_t usart;
    uint8_t slave_id;
    uint8_t rx_buf[256];
    uint8_t tx_buf[256];
    size_t rx_len;
    bool is_initialized;
} modbus_rtu_t;

void modbus_rtu_create(modbus_rtu_t *self, uint8_t slave_id, uint32_t baudrate);

#ifdef __cplusplus
}
#endif

#endif // DRIVER_MODBUS_RTU_H
