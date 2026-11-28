#ifndef DRIVER_WIZ_ETH_H
#define DRIVER_WIZ_ETH_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_eth.h"
#include "esp_netif.h"
#include "spi.h"
#include "dio.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    spi_host_device_t spi_host;
    int sclk_pin;
    int mosi_pin;
    int miso_pin;
    int cs_pin;
    int rst_pin;
    int int_pin;
    uint32_t clock_mhz;
    const char *static_ip;
    const char *netmask;
    const char *gw;
} wiz_eth_config_t;

typedef struct wiz_eth_s {
    spi_t spi;
    dio_t rst_dio;
    wiz_eth_config_t config;
    esp_netif_t *netif;
    esp_eth_handle_t eth_handle;
    bool link_up;
    bool is_initialized;

    // Object methods (Padrão A)
    esp_err_t (*init)(struct wiz_eth_s *self);
    esp_netif_t *(*get_netif)(struct wiz_eth_s *self);
    bool (*is_link_up)(struct wiz_eth_s *self);
} wiz_eth_t;

void wiz_eth_create(wiz_eth_t *self, const wiz_eth_config_t *config);

#ifdef __cplusplus
}
#endif

#endif // DRIVER_WIZ_ETH_H
