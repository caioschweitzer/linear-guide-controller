#include "guia_linear.h"
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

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
    float ol_pwm_pct = self->ol_pwm_pct;
    uint16_t ol_mode = self->ol_mode;
    float ol_coast_pos_mm = self->ol_coast_pos_mm;
    bool sine_active = self->sine_active;
    float sine_center = self->sine_center_mm;
    float sine_amp = self->sine_amp_mm;
    float sine_freq = self->sine_freq_hz;
    uint16_t sine_cycles = self->sine_cycles;
    double sine_elapsed = self->sine_elapsed_s;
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
        self->ol_running = false;
        self->ol_coasting = false;
        self->ol_zero_vel_time_s = 0.0f;
        guia_reset_pid_blocks(self);
        self->servo.brake(&self->servo);
        return;
    }

    if (mode == GUIA_MODE_CLOSED_LOOP) {
        self->ol_running = false;
        self->ol_coasting = false;
        self->ol_zero_vel_time_s = 0.0f;

        if (sine_active) {
            if (sine_cycles > 0 && (sine_elapsed * (double)sine_freq) >= (double)sine_cycles) {
                setpoint_mm = blk_clamp(sine_center, 0.0f, self->max_travel_mm);
                portENTER_CRITICAL(&self->lock);
                self->sine_active = false;
                self->setpoint_mm = setpoint_mm;
                portEXIT_CRITICAL(&self->lock);
            } else {
                double phase = 2.0 * M_PI * (double)sine_freq * sine_elapsed;
                setpoint_mm = blk_clamp(sine_center + sine_amp * (float)sin(phase), 0.0f, self->max_travel_mm);
                double next_elapsed = sine_elapsed + (double)dt;
                portENTER_CRITICAL(&self->lock);
                self->sine_elapsed_s = next_elapsed;
                self->setpoint_mm = setpoint_mm;
                portEXIT_CRITICAL(&self->lock);
            }
        }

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
        self->ol_running = false;
        self->ol_coasting = false;
        self->ol_zero_vel_time_s = 0.0f;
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

    if (mode == GUIA_MODE_OPEN_LOOP) {
        guia_reset_pid_blocks(self);
        uint32_t now_ms = millis();

        if (!self->ol_running) {
            self->ol_running = true;
            self->ol_coasting = false;
            self->ol_zero_vel_time_s = 0.0f;
            self->ol_start_ms = now_ms;
            self->burst_buffer.sample_count = 0;
            self->burst_buffer.status = GUIA_BURST_CAPTURING;
        }

        uint32_t elapsed_ms = now_ms - self->ol_start_ms;
        const float target_travel_mm = self->max_travel_mm * 0.80f; // 536.0 mm
        const float coast_endstop_guard_mm = self->max_travel_mm - 20.0f; // 650.0 mm
        const uint32_t timeout_ms = 7500;

        float applied_duty = ol_pwm_pct;
        if (ol_mode == GUIA_OPEN_LOOP_MODE_COAST) {
            if (!self->ol_coasting && pos_mm >= ol_coast_pos_mm) {
                self->ol_coasting = true;
                self->ol_zero_vel_time_s = 0.0f;
            }
            if (self->ol_coasting) {
                applied_duty = 0.0f;
            }
        }

        // Capture sample directly into GuiaLinear burst buffer
        if (self->burst_buffer.sample_count < GUIA_BURST_MAX_SAMPLES) {
            uint16_t idx = self->burst_buffer.sample_count;
            self->burst_buffer.samples[idx].time_ms = elapsed_ms;
            self->burst_buffer.samples[idx].position_mm = pos_mm;
            self->burst_buffer.samples[idx].velocity_mm_s = vel_mm_s;
            self->burst_buffer.samples[idx].duty_pct = applied_duty;
            self->burst_buffer.sample_count++;
        }

        bool finished = false;
        uint16_t final_burst_status = GUIA_BURST_READY;
        bool use_brake = true;

        if (ol_mode == GUIA_OPEN_LOOP_MODE_COAST) {
            if (self->ol_coasting) {
                if (fabsf(vel_mm_s) <= 2.0f) {
                    self->ol_zero_vel_time_s += dt;
                } else {
                    self->ol_zero_vel_time_s = 0.0f;
                }

                if (self->ol_zero_vel_time_s >= 0.15f) {
                    finished = true;
                    use_brake = false;
                } else if (pos_mm >= coast_endstop_guard_mm) {
                    finished = true;
                    use_brake = true;
                } else if (self->burst_buffer.sample_count >= GUIA_BURST_MAX_SAMPLES || elapsed_ms >= timeout_ms) {
                    finished = true;
                    use_brake = false;
                } else {
                    self->servo.set_effort(&self->servo, 0.0f);
                }
            } else {
                if (pos_mm >= coast_endstop_guard_mm) {
                    finished = true;
                    use_brake = true;
                } else if (elapsed_ms >= timeout_ms) {
                    finished = true;
                    final_burst_status = GUIA_BURST_ABORTED;
                    use_brake = true;
                } else {
                    self->servo.set_effort(&self->servo, applied_duty);
                }
            }
        } else {
            // GUIA_OPEN_LOOP_MODE_BRAKE
            if (pos_mm >= target_travel_mm) {
                finished = true;
                use_brake = true;
            } else if (elapsed_ms >= timeout_ms) {
                finished = true;
                final_burst_status = GUIA_BURST_ABORTED;
                use_brake = true;
            } else {
                self->servo.set_effort(&self->servo, applied_duty);
            }
        }

        if (finished) {
            if (use_brake) {
                self->servo.brake(&self->servo);
            } else {
                self->servo.set_effort(&self->servo, 0.0f);
            }
            self->ol_running = false;
            self->ol_coasting = false;
            self->ol_zero_vel_time_s = 0.0f;

            portENTER_CRITICAL(&self->lock);
            self->burst_buffer.status = final_burst_status;
            self->mode = GUIA_MODE_IDLE;
            self->routine_finished = true;
            portEXIT_CRITICAL(&self->lock);
        }
        return;
    }

    // GUIA_MODE_IDLE
    self->ol_running = false;
    self->ol_coasting = false;
    self->ol_zero_vel_time_s = 0.0f;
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
    self->sine_active = false;
    self->routine_finished = false;
    self->mode = GUIA_MODE_CLOSED_LOOP;
    portEXIT_CRITICAL(&self->lock);
}

static void guia_start_sine_impl(guia_linear_t *self, float center_mm, float amp_mm, float freq_hz, uint16_t cycles) {
    if (!self) return;
    portENTER_CRITICAL(&self->lock);
    self->sine_center_mm = blk_clamp(center_mm, 0.0f, self->max_travel_mm);
    self->sine_amp_mm = blk_clamp(amp_mm, 0.0f, self->max_travel_mm * 0.5f);
    self->sine_freq_hz = (freq_hz > 0.0f) ? freq_hz : 0.25f;
    self->sine_cycles = cycles;
    self->sine_elapsed_s = 0.0;
    self->sine_active = true;
    self->setpoint_mm = self->sine_center_mm;
    self->routine_finished = false;
    self->mode = GUIA_MODE_CLOSED_LOOP;
    portEXIT_CRITICAL(&self->lock);
}

static void guia_stop_sine_impl(guia_linear_t *self) {
    if (!self) return;
    portENTER_CRITICAL(&self->lock);
    self->sine_active = false;
    portEXIT_CRITICAL(&self->lock);
}

static void guia_start_homing_impl(guia_linear_t *self) {
    if (!self) return;
    portENTER_CRITICAL(&self->lock);
    self->routine_finished = false;
    self->mode = GUIA_MODE_HOMING;
    portEXIT_CRITICAL(&self->lock);
}

static void guia_start_open_loop_impl(guia_linear_t *self, float pwm_pct, uint16_t mode, float coast_pos_mm) {
    if (!self) return;
    portENTER_CRITICAL(&self->lock);
    self->ol_pwm_pct = blk_clamp(pwm_pct, 1.0f, 100.0f);
    self->ol_mode = (mode == GUIA_OPEN_LOOP_MODE_COAST) ? GUIA_OPEN_LOOP_MODE_COAST : GUIA_OPEN_LOOP_MODE_BRAKE;
    self->ol_coast_pos_mm = blk_clamp(coast_pos_mm, 50.0f, 536.0f);
    self->burst_buffer.sample_count = 0;
    self->burst_buffer.status = GUIA_BURST_CAPTURING;
    self->routine_finished = false;
    self->mode = GUIA_MODE_OPEN_LOOP;
    portEXIT_CRITICAL(&self->lock);
}

static void guia_stop_idle_impl(guia_linear_t *self) {
    if (!self) return;
    portENTER_CRITICAL(&self->lock);
    self->sine_active = false;
    self->routine_finished = false;
    self->mode = GUIA_MODE_IDLE;
    portEXIT_CRITICAL(&self->lock);
}

static void guia_emergency_stop_impl(guia_linear_t *self) {
    if (!self) return;
    portENTER_CRITICAL(&self->lock);
    self->sine_active = false;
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
    t.setpoint_mm = self->setpoint_mm;
    t.active_mode = self->mode;
    t.sine_active = self->sine_active;
    t.routine_finished = self->routine_finished;
    portEXIT_CRITICAL(&self->lock);

    t.is_home_pressed = self->sensor_home.is_pressed(&self->sensor_home);
    return t;
}

static void guia_get_burst_sample_impl(guia_linear_t *self, uint16_t index,
                                           uint16_t *out_status, uint16_t *out_count, guia_burst_sample_t *out_sample) {
    if (!self) return;

    portENTER_CRITICAL(&self->lock);
    uint16_t status = self->burst_buffer.status;
    uint16_t count = self->burst_buffer.sample_count;
    guia_burst_sample_t sample = {0};
    if (index < count && index < GUIA_BURST_MAX_SAMPLES) {
        sample = self->burst_buffer.samples[index];
    }
    portEXIT_CRITICAL(&self->lock);

    if (out_status) *out_status = status;
    if (out_count) *out_count = count;
    if (out_sample) *out_sample = sample;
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
    self->ol_pwm_pct = 100.0f;
    self->ol_mode = GUIA_OPEN_LOOP_MODE_BRAKE;
    self->ol_coast_pos_mm = 400.0f;
    self->lock = (portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;

    self->init = guia_init_impl;
    self->step = guia_step_impl;
    self->set_setpoint = guia_set_setpoint_impl;
    self->set_pid_gains = guia_set_pid_gains_impl;
    self->start_closed_loop = guia_start_closed_loop_impl;
    self->start_homing = guia_start_homing_impl;
    self->start_open_loop = guia_start_open_loop_impl;
    self->start_sine = guia_start_sine_impl;
    self->stop_sine = guia_stop_sine_impl;
    self->stop_idle = guia_stop_idle_impl;
    self->emergency_stop = guia_emergency_stop_impl;
    self->get_telemetry = guia_get_telemetry_impl;
    self->get_burst_sample = guia_get_burst_sample_impl;
}
