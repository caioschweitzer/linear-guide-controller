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
    void (*set_telemetry)(void *regs_ctx, float pos_mm, float vel_mm_s, float duty_pct,
                          uint16_t state, uint8_t discrete_bits, bool led_on);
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
    iface->set_telemetry = mb_reg_bank_set_telemetry;
}

#ifdef __cplusplus
}
#endif

#endif // DRIVER_MODBUS_IF_H
