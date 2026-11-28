#ifndef DRIVER_MODBUS_IF_H
#define DRIVER_MODBUS_IF_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "modbus_regs.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Transport-agnostic Modbus slave interface (Padrão A Dependency Injection).
 */
typedef struct modbus_if_s {
    void *ctx;
    mb_reg_bank_t *regs;

    esp_err_t (*init)(void *ctx);
    bool (*poll)(void *ctx, uint32_t timeout_ms);
    uint16_t (*pop_command)(void *regs_ctx);
    bool (*pop_remote_emergency)(void *regs_ctx);
    bool (*pop_remote_start)(void *regs_ctx);
    float (*get_setpoint)(void *regs_ctx);
    void (*get_pid_gains)(void *regs_ctx, float *kp, float *ki, float *kd);
    void (*get_open_loop_config)(void *regs_ctx, float *pwm_pct, uint16_t *mode, float *coast_pos_mm);
    void (*get_sine_config)(void *regs_ctx, float *center_mm, float *amp_mm, float *freq_hz, uint16_t *cycles);
    void (*set_setpoint_readback)(void *regs_ctx, float setpoint_mm);
    uint16_t (*get_burst_read_index)(void *regs_ctx);
    void (*set_telemetry)(void *regs_ctx, float pos_mm, float vel_mm_s, float duty_pct,
                          uint16_t state, uint8_t discrete_bits, bool led_on);
    void (*set_burst_sample)(void *regs_ctx, uint16_t status, uint16_t count,
                             uint32_t time_ms, float pos_mm, float vel_mm_s, float duty_pct);
} modbus_if_t;

static inline void modbus_if_bind_bank(modbus_if_t *iface, void *ctx, mb_reg_bank_t *regs,
                                       esp_err_t (*init_fn)(void *),
                                       bool (*poll_fn)(void *, uint32_t)) {
    if (!iface) return;
    iface->ctx = ctx;
    iface->regs = regs;
    iface->init = init_fn;
    iface->poll = poll_fn;
    iface->pop_command = mb_reg_bank_pop_command;
    iface->pop_remote_emergency = mb_reg_bank_pop_remote_emergency;
    iface->pop_remote_start = mb_reg_bank_pop_remote_start;
    iface->get_setpoint = mb_reg_bank_get_setpoint;
    iface->get_pid_gains = mb_reg_bank_get_pid_gains;
    iface->get_open_loop_config = mb_reg_bank_get_open_loop_config;
    iface->get_sine_config = mb_reg_bank_get_sine_config;
    iface->set_setpoint_readback = mb_reg_bank_set_setpoint_readback;
    iface->get_burst_read_index = mb_reg_bank_get_burst_read_index;
    iface->set_telemetry = mb_reg_bank_set_telemetry;
    iface->set_burst_sample = mb_reg_bank_set_burst_sample;
}

#ifdef __cplusplus
}
#endif

#endif // DRIVER_MODBUS_IF_H
