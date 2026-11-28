#ifndef LED_H
#define LED_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "dio.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct led_s {
    dio_t dio;
    bool state;
    uint32_t last_toggle_ms;
    bool is_initialized;

    // Object methods (Padrão A)
    esp_err_t (*init)(struct led_s *self);
    void (*set)(struct led_s *self, bool on);
    void (*toggle)(struct led_s *self);
    void (*update_blink)(struct led_s *self, uint32_t period_ms, uint32_t now_ms);
} led_t;

void led_create(led_t *self, int pin);

#ifdef __cplusplus
}
#endif

#endif // LED_H
