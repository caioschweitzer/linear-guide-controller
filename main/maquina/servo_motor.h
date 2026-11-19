#ifndef SERVO_MOTOR_H
#define SERVO_MOTOR_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "motor.h"
#include "encoder.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct servo_motor_s {
    motor_t motor;
    encoder_t encoder;
    bool is_initialized;

    // Object methods (Padrão A)
    esp_err_t (*init)(struct servo_motor_s *self);
    esp_err_t (*set_effort)(struct servo_motor_s *self, float effort_pct);
    esp_err_t (*brake)(struct servo_motor_s *self);
    int32_t (*get_pulses)(struct servo_motor_s *self);
    esp_err_t (*zero_encoder)(struct servo_motor_s *self);
    float (*get_effort)(struct servo_motor_s *self);
} servo_motor_t;

void servo_motor_create(servo_motor_t *self,
                            int gpio_pwm, int gpio_in1, int gpio_in2, uint32_t pwm_freq_hz,
                            int gpio_enc_a, int gpio_enc_b, uint32_t enc_glitch_ns, int8_t enc_dir_sign);

#ifdef __cplusplus
}
#endif

#endif // SERVO_MOTOR_H
