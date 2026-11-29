#include "guia_linear.h"
#include <math.h>
#include <string.h>

static void guia_reset_pid_blocks(guia_linear_t *self) {
    blk_integrator_reset(&self->st_pid_int);
    blk_derivative_reset(&self->st_pid_d_deriv);
    blk_ema_reset(&self->st_pid_d_ema);
    self->is_saturated = false;
}

static void guia_reset_kinematics_blocks(guia_linear_t *self) {
    blk_derivative_reset(&self->st_vel_deriv);
    blk_ema_reset(&self->st_vel_ema);
    self->current_pos_mm = 0.0f;
    self->current_vel_mm_s = 0.0f;
}

static esp_err_t guia_init_impl(guia_linear_t *self) {
    if (!self) return ESP_ERR_INVALID_ARG;

    esp_err_t err = self->servo.init(&self->servo);
    if (err != ESP_OK) return err;

    err = self->sensor_home.init(&self->sensor_home);
    if (err != ESP_OK) return err;

    guia_reset_kinematics_blocks(self);
    guia_reset_pid_blocks(self);

    self->is_initialized = true;
    return ESP_OK;
}

static void guia_step_impl(guia_linear_t *self, float dt) {
    if (!self || !self->is_initialized) return;

    // 1. Snapshot control parameters from Application boundary
    portENTER_CRITICAL(&self->lock);
    guia_mode_t mode = self->mode;
    float setpoint_mm = self->setpoint_mm;
    float kp = self->kp;
    float ki = self->ki;
    float kd = self->kd;
    portEXIT_CRITICAL(&self->lock);

    // 2. Feedback Block Diagram: Raw Pulses -> Position (mm) -> Filtered Velocity (mm/s)
    int32_t raw_pulses = self->servo.get_pulses(&self->servo);
    float pos_mm = blk_gain((float)raw_pulses, self->mm_per_pulse);
    float vel_raw = blk_derivative(&self->st_vel_deriv, pos_mm, dt);
    float vel_mm_s = blk_lowpass_ema(&self->st_vel_ema, vel_raw, self->alpha_vel);

    self->current_pos_mm = pos_mm;
    self->current_vel_mm_s = vel_mm_s;

    bool home_pressed = self->sensor_home.is_pressed(&self->sensor_home);

    // 3. Mode execution
    if (mode == GUIA_MODE_EMERGENCY) {
        guia_reset_pid_blocks(self);
        self->servo.brake(&self->servo);
        return;
    }

    if (mode == GUIA_MODE_CLOSED_LOOP) {
        // Wire-by-wire Control Block Diagram:
        // Setpoint -> [Clamp 0..670] -> (+) -> [Deadband] -> P / I_aw / D_filt -> (+) -> [Saturation -100..100] -> ServoMotor
        float sp_clamped = blk_clamp(setpoint_mm, 0.0f, self->max_travel_mm);
        float error_mm = blk_sum(sp_clamped, -pos_mm);
        float error_db = blk_deadband(error_mm, self->deadband_mm);

        if (error_db == 0.0f) {
            blk_integrator_reset(&self->st_pid_int);
            self->is_saturated = false;
            self->servo.set_effort(&self->servo, 0.0f);
        } else {
            float u_p = blk_gain(error_db, kp);
            float u_i = blk_integrator_aw(&self->st_pid_int, error_db, ki, dt, self->is_saturated, -100.0f, 100.0f);
            float d_pos = blk_derivative(&self->st_pid_d_deriv, -pos_mm, dt);
            float d_filt = blk_lowpass_ema(&self->st_pid_d_ema, d_pos, self->alpha_d);
            float u_d = blk_gain(d_filt, kd);

            float u_pid = blk_sum3(u_p, u_i, u_d);
            float effort = blk_saturation(u_pid, -100.0f, 100.0f, &self->is_saturated);

            self->servo.set_effort(&self->servo, effort);
        }
        return;
    }

    if (mode == GUIA_MODE_HOMING) {
        guia_reset_pid_blocks(self);

        if (home_pressed) {
            self->servo.brake(&self->servo);
            self->servo.zero_encoder(&self->servo);
            guia_reset_kinematics_blocks(self);

            portENTER_CRITICAL(&self->lock);
            self->mode = GUIA_MODE_IDLE;
            self->routine_finished = true;
            portEXIT_CRITICAL(&self->lock);
        } else {
            self->servo.set_effort(&self->servo, -60.0f);
        }
        return;
    }

    // GUIA_MODE_IDLE
    guia_reset_pid_blocks(self);
    self->servo.set_effort(&self->servo, 0.0f);
}

static void guia_set_setpoint_impl(guia_linear_t *self, float setpoint_mm) {
    if (!self) return;
    portENTER_CRITICAL(&self->lock);
    self->setpoint_mm = blk_clamp(setpoint_mm, 0.0f, self->max_travel_mm);
    portEXIT_CRITICAL(&self->lock);
}

static void guia_set_pid_gains_impl(guia_linear_t *self, float kp, float ki, float kd) {
    if (!self) return;
    portENTER_CRITICAL(&self->lock);
    self->kp = kp;
    self->ki = ki;
    self->kd = kd;
    portEXIT_CRITICAL(&self->lock);
}

static void guia_start_closed_loop_impl(guia_linear_t *self) {
    if (!self) return;
    portENTER_CRITICAL(&self->lock);
    self->routine_finished = false;
    self->mode = GUIA_MODE_CLOSED_LOOP;
    portEXIT_CRITICAL(&self->lock);
}

static void guia_start_homing_impl(guia_linear_t *self) {
    if (!self) return;
    portENTER_CRITICAL(&self->lock);
    self->routine_finished = false;
    self->mode = GUIA_MODE_HOMING;
    portEXIT_CRITICAL(&self->lock);
}

static void guia_stop_idle_impl(guia_linear_t *self) {
    if (!self) return;
    portENTER_CRITICAL(&self->lock);
    self->routine_finished = false;
    self->mode = GUIA_MODE_IDLE;
    portEXIT_CRITICAL(&self->lock);
}

static void guia_emergency_stop_impl(guia_linear_t *self) {
    if (!self) return;
    portENTER_CRITICAL(&self->lock);
    self->routine_finished = false;
    self->mode = GUIA_MODE_EMERGENCY;
    portEXIT_CRITICAL(&self->lock);
}

static guia_telemetry_t guia_get_telemetry_impl(guia_linear_t *self) {
    guia_telemetry_t t = {0};
    if (!self) return t;

    portENTER_CRITICAL(&self->lock);
    t.position_mm = self->current_pos_mm;
    t.velocity_mm_s = self->current_vel_mm_s;
    t.effort_pct = self->servo.get_effort(&self->servo);
    t.active_mode = self->mode;
    t.routine_finished = self->routine_finished;
    portEXIT_CRITICAL(&self->lock);

    t.is_home_pressed = self->sensor_home.is_pressed(&self->sensor_home);
    return t;
}

void guia_linear_create(guia_linear_t *self,
                        int gpio_pwm, int gpio_in1, int gpio_in2, uint32_t pwm_freq_hz,
                        int gpio_enc_a, int gpio_enc_b, uint32_t enc_glitch_ns,
                        int gpio_home_sensor) {
    if (!self) return;
    memset(self, 0, sizeof(*self));

    servo_motor_create(&self->servo, gpio_pwm, gpio_in1, gpio_in2, pwm_freq_hz,
                       gpio_enc_a, gpio_enc_b, enc_glitch_ns, 1);

    // Home Sensor (GPIO 37): NC wired to GND with internal pull-up -> Active-HIGH when triggered
    botao_create(&self->sensor_home, gpio_home_sensor, true, DIO_PULL_UP, DIO_INTR_NONE);

    self->max_travel_mm = GUIA_MAX_TRAVEL_MM;
    self->mm_per_pulse = GUIA_MM_PER_PULSE;
    self->alpha_vel = 0.2f;
    self->kp = 2.0f;
    self->ki = 0.5f;
    self->kd = 0.05f;
    self->deadband_mm = 0.05f;
    self->alpha_d = 0.15f;

    self->mode = GUIA_MODE_IDLE;
    self->lock = (portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;

    self->init = guia_init_impl;
    self->step = guia_step_impl;
    self->set_setpoint = guia_set_setpoint_impl;
    self->set_pid_gains = guia_set_pid_gains_impl;
    self->start_closed_loop = guia_start_closed_loop_impl;
    self->start_homing = guia_start_homing_impl;
    self->stop_idle = guia_stop_idle_impl;
    self->emergency_stop = guia_emergency_stop_impl;
    self->get_telemetry = guia_get_telemetry_impl;
}
