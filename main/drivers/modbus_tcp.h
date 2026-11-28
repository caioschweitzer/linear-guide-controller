#ifndef DRIVER_MODBUS_TCP_H
#define DRIVER_MODBUS_TCP_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_netif.h"
#include "modbus_if.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct modbus_tcp_s {
    modbus_if_t iface;
    mb_reg_bank_t regs;
    esp_netif_t *netif; // Injected network interface (e.g. from wiz_eth_t)
    uint8_t slave_id;
    uint16_t tcp_port;
    void *mbc_handle;
    bool is_initialized;
} modbus_tcp_t;

void modbus_tcp_create(modbus_tcp_t *self, esp_netif_t *netif, uint8_t slave_id, uint16_t tcp_port);

#ifdef __cplusplus
}
#endif

#endif // DRIVER_MODBUS_TCP_H
