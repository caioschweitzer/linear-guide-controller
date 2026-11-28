#include "servo_motor.h"

static esp_err_t servo_init_impl(servo_motor_t *self) {
    if (!self) return ESP_ERR_INVALID_ARG;

    esp_err_t err = self->motor.init(&self->motor);
    if (err != ESP_OK) return err;

    err = self->encoder.init(&self->encoder);
    if (err != ESP_OK) return err;

    self->is_initialized = true;
    return ESP_OK;
}

static esp_err_t servo_set_effort_impl(servo_motor_t *self, float effort_pct) {
    if (!self || !self->is_initialized) return ESP_ERR_INVALID_STATE;
    return self->motor.set_effort(&self->motor, effort_pct);
}

static esp_err_t servo_brake_impl(servo_motor_t *self) {
    if (!self || !self->is_initialized) return ESP_ERR_INVALID_STATE;
    return self->motor.brake(&self->motor);
}

static int32_t servo_get_pulses_impl(servo_motor_t *self) {
    if (!self || !self->is_initialized) return 0;
    return self->encoder.get_pulses(&self->encoder);
}

static esp_err_t servo_zero_encoder_impl(servo_motor_t *self) {
    if (!self || !self->is_initialized) return ESP_ERR_INVALID_STATE;
    return self->encoder.reset(&self->encoder);
}

static float servo_get_effort_impl(servo_motor_t *self) {
    if (!self) return 0.0f;
    return self->motor.current_effort;
}

void servo_motor_create(servo_motor_t *self,
                            int gpio_pwm, int gpio_in1, int gpio_in2, uint32_t pwm_freq_hz,
                            int gpio_enc_a, int gpio_enc_b, uint32_t enc_glitch_ns, int8_t enc_dir_sign) {
    if (!self) return;

    motor_create(&self->motor, gpio_pwm, gpio_in1, gpio_in2, pwm_freq_hz);
    encoder_create(&self->encoder, gpio_enc_a, gpio_enc_b, enc_glitch_ns, enc_dir_sign);
    self->is_initialized = false;

    self->init = servo_init_impl;
    self->set_effort = servo_set_effort_impl;
    self->brake = servo_brake_impl;
    self->get_pulses = servo_get_pulses_impl;
    self->zero_encoder = servo_zero_encoder_impl;
    self->get_effort = servo_get_effort_impl;
}
