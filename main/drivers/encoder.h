#ifndef ENCODER_H
#define ENCODER_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "pcnt.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct encoder_s {
    pcnt_t pcnt;
    int8_t direction_sign; // +1 or -1
    int32_t zero_offset;
    bool is_initialized;

    // Object methods (Padrão A)
    esp_err_t (*init)(struct encoder_s *self);
    int32_t (*get_pulses)(struct encoder_s *self);
    esp_err_t (*reset)(struct encoder_s *self);
} encoder_t;

void encoder_create(encoder_t *self, int gpio_a, int gpio_b, uint32_t max_glitch_ns, int8_t direction_sign);

#ifdef __cplusplus
}
#endif

#endif // ENCODER_H
