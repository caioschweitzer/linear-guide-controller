#include "i2c.h"

static esp_err_t i2c_init_impl(i2c_t *self) {
    if (!self) return ESP_ERR_INVALID_ARG;

    if (self->is_initialized) {
        return ESP_OK;
    }

    i2c_master_bus_config_t bus_config = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = (gpio_num_t)self->sda_pin,
        .scl_io_num = (gpio_num_t)self->scl_pin,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };

    esp_err_t err = i2c_new_master_bus(&bus_config, &self->bus_handle);
    if (err != ESP_OK) return err;

    i2c_device_config_t dev_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = self->dev_addr,
        .scl_speed_hz = self->clk_speed_hz,
    };

    err = i2c_master_bus_add_device(self->bus_handle, &dev_config, &self->dev_handle);
    if (err != ESP_OK) return err;

    self->is_initialized = true;
    return ESP_OK;
}

static bool i2c_write_bytes_impl(i2c_t *self, const uint8_t *data, size_t len) {
    if (!self || !self->is_initialized || !self->dev_handle || !data || len == 0) {
        return false;
    }
    return (i2c_master_transmit(self->dev_handle, data, len, (int)self->timeout_ms) == ESP_OK);
}

void i2c_create(i2c_t *self, int sda_pin, int scl_pin, uint8_t dev_addr, uint32_t clk_speed_hz) {
    if (!self) return;
    self->sda_pin = sda_pin;
    self->scl_pin = scl_pin;
    self->dev_addr = dev_addr;
    self->clk_speed_hz = clk_speed_hz;
    self->timeout_ms = 50;
    self->is_initialized = false;
    self->bus_handle = NULL;
    self->dev_handle = NULL;

    self->init = i2c_init_impl;
    self->write_bytes = i2c_write_bytes_impl;
}
