#ifndef MOTOR_H
#define MOTOR_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "pwm.h"
#include "dio.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct motor_s {
    pwm_t pwm;
    dio_t in1;
    dio_t in2;
    float current_effort;
    int last_direction; // +1: forward, -1: reverse, 0: brake/coast
    bool is_initialized;

    // Object methods (Padrão A)
    esp_err_t (*init)(struct motor_s *self);
    esp_err_t (*set_effort)(struct motor_s *self, float effort_pct);
    esp_err_t (*brake)(struct motor_s *self);
} motor_t;

void motor_create(motor_t *self, int gpio_pwm, int gpio_in1, int gpio_in2, uint32_t pwm_freq_hz);

#ifdef __cplusplus
}
#endif

#endif // MOTOR_H
