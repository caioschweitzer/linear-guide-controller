#include "spi.h"

static esp_err_t spi_init_impl(spi_t *self) {
    if (!self) return ESP_ERR_INVALID_ARG;
    if (self->is_initialized) return ESP_OK;

    spi_bus_config_t buscfg = {
        .miso_io_num = self->miso_pin,
        .mosi_io_num = self->mosi_pin,
        .sclk_io_num = self->sclk_pin,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 0,
    };

    esp_err_t err = spi_bus_initialize(self->host, &buscfg, SPI_DMA_CH_AUTO);
    if (err == ESP_ERR_INVALID_STATE) {
        err = ESP_OK; // Bus already initialized
    }
    if (err == ESP_OK) {
        self->is_initialized = true;
    }
    return err;
}

void spi_create(spi_t *self, spi_host_device_t host, int sclk_pin, int mosi_pin, int miso_pin) {
    if (!self) return;
    self->host = host;
    self->sclk_pin = sclk_pin;
    self->mosi_pin = mosi_pin;
    self->miso_pin = miso_pin;
    self->is_initialized = false;
    self->init = spi_init_impl;
}
