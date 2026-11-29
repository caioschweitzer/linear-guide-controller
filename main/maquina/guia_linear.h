#ifndef GUIA_LINEAR_H
#define GUIA_LINEAR_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "timer.h"
#include "botao.h"
#include "control_blocks.h"
#include "servo_motor.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GUIA_MAX_TRAVEL_MM          670.0f
#define GUIA_MM_PER_PULSE           0.0424115f

typedef enum {
    GUIA_MODE_IDLE = 0,
    GUIA_MODE_CLOSED_LOOP = 1,
    GUIA_MODE_EMERGENCY = 2,
    GUIA_MODE_HOMING = 3
} guia_mode_t;

typedef struct {
    float position_mm;
    float velocity_mm_s;
    float effort_pct;
    guia_mode_t active_mode;
    bool is_home_pressed;
    bool routine_finished; // Set true when HOMING completes autonomously
} guia_telemetry_t;

typedef struct guia_linear_s {
    // Physical sub-machines and sensors
    servo_motor_t servo;
    botao_t sensor_home;

    // Kinematics & control block parameters
    float max_travel_mm;
    float mm_per_pulse;
    float alpha_vel;
    float kp;
    float ki;
    float kd;
    float deadband_mm;
    float alpha_d;

    // Control block states
    blk_derivative_t st_vel_deriv;
    blk_ema_t st_vel_ema;
    blk_integrator_t st_pid_int;
    blk_derivative_t st_pid_d_deriv;
    blk_ema_t st_pid_d_ema;
    bool is_saturated;

    // Active command & telemetry state
    guia_mode_t mode;
    float setpoint_mm;
    float current_pos_mm;
    float current_vel_mm_s;
    bool routine_finished;

    // Thread-safety boundary with Application layer
    portMUX_TYPE lock;
    bool is_initialized;

    // Object methods (Padrão A)
    esp_err_t (*init)(struct guia_linear_s *self);
    void (*step)(struct guia_linear_s *self, float dt);
    void (*set_setpoint)(struct guia_linear_s *self, float setpoint_mm);
    void (*set_pid_gains)(struct guia_linear_s *self, float kp, float ki, float kd);
    void (*start_closed_loop)(struct guia_linear_s *self);
    void (*start_homing)(struct guia_linear_s *self);
    void (*stop_idle)(struct guia_linear_s *self);
    void (*emergency_stop)(struct guia_linear_s *self);
    guia_telemetry_t (*get_telemetry)(struct guia_linear_s *self);
} guia_linear_t;

void guia_linear_create(guia_linear_t *self,
                        int gpio_pwm, int gpio_in1, int gpio_in2, uint32_t pwm_freq_hz,
                        int gpio_enc_a, int gpio_enc_b, uint32_t enc_glitch_ns,
                        int gpio_home_sensor);

#ifdef __cplusplus
}
#endif

#endif // GUIA_LINEAR_H
