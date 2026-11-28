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
#define GUIA_BURST_MAX_SAMPLES      825
#define GUIA_OPEN_LOOP_MODE_BRAKE   0
#define GUIA_OPEN_LOOP_MODE_COAST   1

typedef enum {
    GUIA_MODE_IDLE = 0,
    GUIA_MODE_CLOSED_LOOP = 1,
    GUIA_MODE_EMERGENCY = 2,
    GUIA_MODE_HOMING = 3,
    GUIA_MODE_OPEN_LOOP = 4
} guia_mode_t;

typedef enum {
    GUIA_BURST_IDLE = 0,
    GUIA_BURST_CAPTURING = 1,
    GUIA_BURST_READY = 2,
    GUIA_BURST_ABORTED = 3
} guia_burst_status_t;

typedef struct {
    uint32_t time_ms;
    float position_mm;
    float velocity_mm_s;
    float duty_pct;
} guia_burst_sample_t;

typedef struct {
    guia_burst_sample_t samples[GUIA_BURST_MAX_SAMPLES];
    uint16_t sample_count;
    uint16_t status;
} guia_burst_buffer_t;

typedef struct {
    float position_mm;
    float velocity_mm_s;
    float effort_pct;
    float setpoint_mm;
    guia_mode_t active_mode;
    bool is_home_pressed;
    bool sine_active;
    bool routine_finished; // Set true when HOMING or OPEN_LOOP completes autonomously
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

    // Open-loop essay internal state
    float ol_pwm_pct;
    uint16_t ol_mode;
    float ol_coast_pos_mm;
    bool ol_running;
    bool ol_coasting;
    uint32_t ol_start_ms;
    float ol_zero_vel_time_s;
    guia_burst_buffer_t burst_buffer;

    // Native 1000 Hz sine-wave trajectory generator state
    bool sine_active;
    float sine_center_mm;
    float sine_amp_mm;
    float sine_freq_hz;
    uint16_t sine_cycles;
    double sine_elapsed_s;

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
    void (*start_open_loop)(struct guia_linear_s *self, float pwm_pct, uint16_t mode, float coast_pos_mm);
    void (*start_sine)(struct guia_linear_s *self, float center_mm, float amp_mm, float freq_hz, uint16_t cycles);
    void (*stop_sine)(struct guia_linear_s *self);
    void (*stop_idle)(struct guia_linear_s *self);
    void (*emergency_stop)(struct guia_linear_s *self);
    guia_telemetry_t (*get_telemetry)(struct guia_linear_s *self);
    void (*get_burst_sample)(struct guia_linear_s *self, uint16_t index,
                             uint16_t *out_status, uint16_t *out_count, guia_burst_sample_t *out_sample);
} guia_linear_t;

void guia_linear_create(guia_linear_t *self,
                            int gpio_pwm, int gpio_in1, int gpio_in2, uint32_t pwm_freq_hz,
                            int gpio_enc_a, int gpio_enc_b, uint32_t enc_glitch_ns,
                            int gpio_home_sensor);

#ifdef __cplusplus
}
#endif

#endif // GUIA_LINEAR_H
