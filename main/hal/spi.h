#ifndef HAL_SPI_H
#define HAL_SPI_H

#include <stdbool.h>
#include "esp_err.h"
#include "driver/spi_master.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct spi_s {
    spi_host_device_t host;
    int sclk_pin;
    int mosi_pin;
    int miso_pin;
    bool is_initialized;

    // Object methods (Padrão A)
    esp_err_t (*init)(struct spi_s *self);
} spi_t;

void spi_create(spi_t *self, spi_host_device_t host, int sclk_pin, int mosi_pin, int miso_pin);

#ifdef __cplusplus
}
#endif

#endif // HAL_SPI_H
