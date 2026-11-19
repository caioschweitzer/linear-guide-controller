#ifndef DISPLAY_H
#define DISPLAY_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "i2c.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct display_s {
    i2c_t i2c;
    bool is_connected;
    uint32_t last_reconnect_ms;
    uint32_t last_update_ms;
    char line1_cache[17];
    char line2_cache[17];

    // Object methods (Padrão A)
    esp_err_t (*init)(struct display_s *self);
    bool (*write_lines)(struct display_s *self, const char *line1, const char *line2, uint32_t now_ms);
} display_t;

void display_create(display_t *self, int sda_pin, int scl_pin, uint8_t i2c_addr, uint32_t clk_speed_hz);

#ifdef __cplusplus
}
#endif

#endif // DISPLAY_H
