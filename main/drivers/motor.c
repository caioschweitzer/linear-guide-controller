#include "motor.h"
#include "timer.h"
#include <math.h>

static esp_err_t motor_brake_impl(motor_t *self) {
    if (!self || !self->is_initialized) return ESP_ERR_INVALID_STATE;

    self->pwm.set_duty(&self->pwm, 0.0f);
    self->in1.write(&self->in1, false);
    self->in2.write(&self->in2, false);
    self->last_direction = 0;
    self->current_effort = 0.0f;
    return ESP_OK;
}

static esp_err_t motor_init_impl(motor_t *self) {
    if (!self) return ESP_ERR_INVALID_ARG;

    esp_err_t err = self->in1.init(&self->in1);
    if (err != ESP_OK) return err;

    err = self->in2.init(&self->in2);
    if (err != ESP_OK) return err;

    self->in1.write(&self->in1, false);
    self->in2.write(&self->in2, false);

    err = self->pwm.init(&self->pwm);
    if (err != ESP_OK) return err;

    self->current_effort = 0.0f;
    self->last_direction = 0;
    self->is_initialized = true;
    return ESP_OK;
}

static esp_err_t motor_set_effort_impl(motor_t *self, float effort_pct) {
    if (!self || !self->is_initialized) return ESP_ERR_INVALID_STATE;

    if (isnan(effort_pct) || isinf(effort_pct)) {
        return motor_brake_impl(self);
    }

    if (effort_pct > 100.0f) effort_pct = 100.0f;
    if (effort_pct < -100.0f) effort_pct = -100.0f;

    int target_dir = 0;
    if (effort_pct > 0.0f) target_dir = 1;
    else if (effort_pct < 0.0f) target_dir = -1;

    // Passive short-brake transition on direction reversal
    if (self->last_direction != 0 && target_dir != 0 && self->last_direction != target_dir) {
        motor_brake_impl(self);
        delay_us(100);
    }

    self->pwm.set_duty(&self->pwm, fabsf(effort_pct));

    if (target_dir == 1) {
        self->in1.write(&self->in1, true);
        self->in2.write(&self->in2, false);
    } else if (target_dir == -1) {
        self->in1.write(&self->in1, false);
        self->in2.write(&self->in2, true);
    } else {
        self->in1.write(&self->in1, false);
        self->in2.write(&self->in2, false);
    }

    self->last_direction = target_dir;
    self->current_effort = effort_pct;
    return ESP_OK;
}

void motor_create(motor_t *self, int gpio_pwm, int gpio_in1, int gpio_in2, uint32_t pwm_freq_hz) {
    if (!self) return;

    pwm_create(&self->pwm, gpio_pwm, pwm_freq_hz);
    dio_create(&self->in1, gpio_in1, DIO_OUTPUT, DIO_PULL_NONE, DIO_INTR_NONE);
    dio_create(&self->in2, gpio_in2, DIO_OUTPUT, DIO_PULL_NONE, DIO_INTR_NONE);

    self->current_effort = 0.0f;
    self->last_direction = 0;
    self->is_initialized = false;

    self->init = motor_init_impl;
    self->set_effort = motor_set_effort_impl;
    self->brake = motor_brake_impl;
}
