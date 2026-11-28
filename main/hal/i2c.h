#ifndef I2C_H
#define I2C_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct i2c_s {
    int sda_pin;
    int scl_pin;
    uint8_t dev_addr;
    uint32_t clk_speed_hz;
    uint32_t timeout_ms;
    bool is_initialized;

    i2c_master_bus_handle_t bus_handle;
    i2c_master_dev_handle_t dev_handle;

    // Object methods (Padrão A)
    esp_err_t (*init)(struct i2c_s *self);
    bool (*write_bytes)(struct i2c_s *self, const uint8_t *data, size_t len);
} i2c_t;

void i2c_create(i2c_t *self, int sda_pin, int scl_pin, uint8_t dev_addr, uint32_t clk_speed_hz);

#ifdef __cplusplus
}
#endif

#endif // I2C_H
