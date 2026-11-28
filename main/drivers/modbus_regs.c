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
    bank->holding.burst_read_index = 0;
    mb_float_to_regs(100.0f, &bank->holding.open_loop_pwm_hi, &bank->holding.open_loop_pwm_lo);
    bank->holding.open_loop_mode = 0;
    mb_float_to_regs(400.0f, &bank->holding.open_loop_coast_pos_hi, &bank->holding.open_loop_coast_pos_lo);
    mb_float_to_regs(250.0f, &bank->holding.sine_center_hi, &bank->holding.sine_center_lo);
    mb_float_to_regs(100.0f, &bank->holding.sine_amp_hi, &bank->holding.sine_amp_lo);
    mb_float_to_regs(0.25f, &bank->holding.sine_freq_hi, &bank->holding.sine_freq_lo);
    bank->holding.sine_cycles = 0;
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

void mb_reg_bank_get_open_loop_config(void *ctx, float *pwm_pct, uint16_t *mode, float *coast_pos_mm) {
    mb_reg_bank_t *bank = (mb_reg_bank_t *)ctx;
    if (!bank) return;

    float pwm = mb_regs_to_float(bank->holding.open_loop_pwm_hi, bank->holding.open_loop_pwm_lo);
    if (isnan(pwm) || isinf(pwm)) pwm = 100.0f;
    else if (pwm < 1.0f) pwm = 1.0f;
    else if (pwm > 100.0f) pwm = 100.0f;
    mb_float_to_regs(pwm, &bank->holding.open_loop_pwm_hi, &bank->holding.open_loop_pwm_lo);

    uint16_t m = (bank->holding.open_loop_mode == 1) ? 1 : 0;
    bank->holding.open_loop_mode = m;

    float coast_pos = mb_regs_to_float(bank->holding.open_loop_coast_pos_hi, bank->holding.open_loop_coast_pos_lo);
    if (isnan(coast_pos) || isinf(coast_pos)) coast_pos = 400.0f;
    else if (coast_pos < 50.0f) coast_pos = 50.0f;
    else if (coast_pos > 536.0f) coast_pos = 536.0f;
    mb_float_to_regs(coast_pos, &bank->holding.open_loop_coast_pos_hi, &bank->holding.open_loop_coast_pos_lo);

    if (pwm_pct) *pwm_pct = pwm;
    if (mode) *mode = m;
    if (coast_pos_mm) *coast_pos_mm = coast_pos;
}

void mb_reg_bank_get_sine_config(void *ctx, float *center_mm, float *amp_mm, float *freq_hz, uint16_t *cycles) {
    mb_reg_bank_t *bank = (mb_reg_bank_t *)ctx;
    if (!bank) return;
    float center = mb_regs_to_float(bank->holding.sine_center_hi, bank->holding.sine_center_lo);
    float amp = mb_regs_to_float(bank->holding.sine_amp_hi, bank->holding.sine_amp_lo);
    float freq = mb_regs_to_float(bank->holding.sine_freq_hi, bank->holding.sine_freq_lo);
    if (isnan(center) || isinf(center) || center < 0.0f) center = 0.0f;
    if (center > 670.0f) center = 670.0f;
    if (isnan(amp) || isinf(amp) || amp < 0.0f) amp = 0.0f;
    if (amp > 335.0f) amp = 335.0f;
    if (isnan(freq) || isinf(freq) || freq <= 0.0f) freq = 0.25f;
    if (freq > 10.0f) freq = 10.0f;
    if (center_mm) *center_mm = center;
    if (amp_mm) *amp_mm = amp;
    if (freq_hz) *freq_hz = freq;
    if (cycles) *cycles = bank->holding.sine_cycles;
}

void mb_reg_bank_set_setpoint_readback(void *ctx, float setpoint_mm) {
    mb_reg_bank_t *bank = (mb_reg_bank_t *)ctx;
    if (!bank) return;
    mb_float_to_regs(setpoint_mm, &bank->holding.setpoint_hi, &bank->holding.setpoint_lo);
}

uint16_t mb_reg_bank_get_burst_read_index(void *ctx) {
    mb_reg_bank_t *bank = (mb_reg_bank_t *)ctx;
    if (!bank) return 0;
    return bank->holding.burst_read_index;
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

void mb_reg_bank_set_burst_sample(void *ctx, uint16_t status, uint16_t count,
                                  uint32_t time_ms, float pos_mm, float vel_mm_s, float duty_pct) {
    mb_reg_bank_t *bank = (mb_reg_bank_t *)ctx;
    if (!bank) return;
    bank->input.burst_status = status;
    bank->input.burst_sample_count = count;
    bank->input.sample_time_hi = (uint16_t)((time_ms >> 16) & 0xFFFF);
    bank->input.sample_time_lo = (uint16_t)(time_ms & 0xFFFF);
    mb_float_to_regs(pos_mm, &bank->input.sample_pos_hi, &bank->input.sample_pos_lo);
    mb_float_to_regs(vel_mm_s, &bank->input.sample_vel_hi, &bank->input.sample_vel_lo);
    mb_float_to_regs(duty_pct, &bank->input.sample_duty_hi, &bank->input.sample_duty_lo);
}
