#include "modbus_regs.h"
#include <math.h>
#include <string.h>

void mb_float_to_regs(float src, uint16_t *hi, uint16_t *lo) {
    uint32_t val = 0;
    memcpy(&val, &src, sizeof(float));
    *hi = (uint16_t)((val >> 16) & 0xFFFF);
    *lo = (uint16_t)(val & 0xFFFF);
}

float mb_regs_to_float(uint16_t hi, uint16_t lo) {
    uint32_t val = ((uint32_t)hi << 16) | (uint32_t)lo;
    float result = 0.0f;
    memcpy(&result, &val, sizeof(float));
    return result;
}

void mb_reg_bank_init(mb_reg_bank_t *bank) {
    if (!bank) return;
    memset(bank, 0, sizeof(*bank));

    mb_float_to_regs(0.0f, &bank->holding.setpoint_hi, &bank->holding.setpoint_lo);
    bank->holding.command = MB_CMD_NONE;
    mb_float_to_regs(2.0f, &bank->holding.kp_hi, &bank->holding.kp_lo);
    mb_float_to_regs(0.5f, &bank->holding.ki_hi, &bank->holding.ki_lo);
    mb_float_to_regs(0.05f, &bank->holding.kd_hi, &bank->holding.kd_lo);
}

uint16_t mb_reg_bank_pop_command(void *ctx) {
    mb_reg_bank_t *bank = (mb_reg_bank_t *)ctx;
    if (!bank) return MB_CMD_NONE;
    uint16_t cmd = bank->holding.command;
    if (cmd != MB_CMD_NONE) {
        bank->holding.command = MB_CMD_NONE;
    }
    return cmd;
}

bool mb_reg_bank_pop_remote_emergency(void *ctx) {
    mb_reg_bank_t *bank = (mb_reg_bank_t *)ctx;
    if (!bank) return false;
    if (bank->coils & (1U << 1)) {
        bank->coils &= (uint8_t)~(1U << 1);
        return true;
    }
    return false;
}

bool mb_reg_bank_pop_remote_start(void *ctx) {
    mb_reg_bank_t *bank = (mb_reg_bank_t *)ctx;
    if (!bank) return false;
    if (bank->coils & (1U << 2)) {
        bank->coils &= (uint8_t)~(1U << 2);
        return true;
    }
    return false;
}

float mb_reg_bank_get_setpoint(void *ctx) {
    mb_reg_bank_t *bank = (mb_reg_bank_t *)ctx;
    if (!bank) return 0.0f;
    float sp = mb_regs_to_float(bank->holding.setpoint_hi, bank->holding.setpoint_lo);
    if (isnan(sp) || isinf(sp)) return 0.0f;
    return sp;
}

void mb_reg_bank_get_pid_gains(void *ctx, float *kp, float *ki, float *kd) {
    mb_reg_bank_t *bank = (mb_reg_bank_t *)ctx;
    if (!bank) return;
    float p = mb_regs_to_float(bank->holding.kp_hi, bank->holding.kp_lo);
    float i = mb_regs_to_float(bank->holding.ki_hi, bank->holding.ki_lo);
    float d = mb_regs_to_float(bank->holding.kd_hi, bank->holding.kd_lo);

    if (kp && !isnan(p) && !isinf(p) && p >= 0.0f) *kp = p;
    if (ki && !isnan(i) && !isinf(i) && i >= 0.0f) *ki = i;
    if (kd && !isnan(d) && !isinf(d) && d >= 0.0f) *kd = d;
}

void mb_reg_bank_set_telemetry(void *ctx, float pos_mm, float vel_mm_s, float duty_pct,
                               uint16_t state, uint8_t discrete_bits, bool led_on) {
    mb_reg_bank_t *bank = (mb_reg_bank_t *)ctx;
    if (!bank) return;
    mb_float_to_regs(pos_mm, &bank->input.pos_hi, &bank->input.pos_lo);
    mb_float_to_regs(vel_mm_s, &bank->input.vel_hi, &bank->input.vel_lo);
    mb_float_to_regs(duty_pct, &bank->input.duty_hi, &bank->input.duty_lo);
    bank->input.state = state;
    bank->discrete_inputs = discrete_bits;
    if (led_on) {
        bank->coils |= (1U << 0);
    } else {
        bank->coils &= (uint8_t)~(1U << 0);
    }
}
