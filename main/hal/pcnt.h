#ifndef PCNT_H
#define PCNT_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "driver/pulse_cnt.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PCNT_WATCHPOINT_MAX  30000
#define PCNT_WATCHPOINT_MIN (-30000)

typedef struct pcnt_s {
    int gpio_a;
    int gpio_b;
    uint32_t max_glitch_ns;
    volatile int32_t accumulated_overflows;
    bool is_initialized;

    pcnt_unit_handle_t unit;
    pcnt_channel_handle_t chan_a;
    pcnt_channel_handle_t chan_b;
    portMUX_TYPE spinlock;

    // Object methods (Padrão A)
    esp_err_t (*init)(struct pcnt_s *self);
    int32_t (*get_count)(struct pcnt_s *self);
    esp_err_t (*clear)(struct pcnt_s *self);
} pcnt_t;

void pcnt_create(pcnt_t *self, int gpio_a, int gpio_b, uint32_t max_glitch_ns);

#ifdef __cplusplus
}
#endif

#endif // PCNT_H
