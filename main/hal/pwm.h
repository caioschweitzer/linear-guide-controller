#ifndef PWM_H
#define PWM_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "driver/mcpwm_prelude.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PWM_RESOLUTION_HZ 10000000

typedef struct pwm_s {
    int pin;
    uint32_t freq_hz;
    uint32_t period_ticks;
    float current_duty_pct;
    bool is_initialized;

    mcpwm_timer_handle_t timer;
    mcpwm_oper_handle_t oper;
    mcpwm_cmpr_handle_t cmpr;
    mcpwm_gen_handle_t gen;

    // Object methods (Padrão A)
    esp_err_t (*init)(struct pwm_s *self);
    esp_err_t (*set_duty)(struct pwm_s *self, float duty_pct);
} pwm_t;

void pwm_create(pwm_t *self, int pin, uint32_t freq_hz);

#ifdef __cplusplus
}
#endif

#endif // PWM_H
