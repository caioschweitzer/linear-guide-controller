#ifndef DRIVER_MODBUS_REGS_H
#define DRIVER_MODBUS_REGS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MB_DEFAULT_SLAVE_ADDR      1
#define MB_DEFAULT_BAUDRATE        115200
#define MB_DEFAULT_TCP_PORT        502

// Modbus Command Register Flags
#define MB_CMD_NONE                0
#define MB_CMD_START               1
#define MB_CMD_STOP                2
#define MB_CMD_RESET               3
#define MB_CMD_HOME                4
#define MB_CMD_OPEN_LOOP_TEST      5
#define MB_CMD_SINE_START          6
#define MB_CMD_SINE_STOP           7
#define MB_CMD_SIMULATE_EMERGENCY  99

// Register Counts
#define MB_HOLDING_REG_COUNT       22
#define MB_INPUT_REG_COUNT         17
#define MB_DISCRETE_REG_COUNT      4
#define MB_COIL_REG_COUNT          3

typedef struct {
    uint16_t setpoint_hi;            // 0x0000 Float32 MSW
    uint16_t setpoint_lo;            // 0x0001 Float32 LSW
    uint16_t command;                // 0x0002 uint16
    uint16_t kp_hi;                  // 0x0003 Float32 MSW
    uint16_t kp_lo;                  // 0x0004 Float32 LSW
    uint16_t ki_hi;                  // 0x0005 Float32 MSW
    uint16_t ki_lo;                  // 0x0006 Float32 LSW
    uint16_t kd_hi;                  // 0x0007 Float32 MSW
    uint16_t kd_lo;                  // 0x0008 Float32 LSW
    uint16_t burst_read_index;       // 0x0009 uint16
    uint16_t open_loop_pwm_hi;       // 0x000A Float32 MSW
    uint16_t open_loop_pwm_lo;       // 0x000B Float32 LSW
    uint16_t open_loop_mode;         // 0x000C uint16 (0: BRAKE, 1: COAST)
    uint16_t open_loop_coast_pos_hi; // 0x000D Float32 MSW
    uint16_t open_loop_coast_pos_lo; // 0x000E Float32 LSW
    uint16_t sine_center_hi;         // 0x000F Float32 MSW
    uint16_t sine_center_lo;         // 0x0010 Float32 LSW
    uint16_t sine_amp_hi;            // 0x0011 Float32 MSW
    uint16_t sine_amp_lo;            // 0x0012 Float32 LSW
    uint16_t sine_freq_hi;           // 0x0013 Float32 MSW
    uint16_t sine_freq_lo;           // 0x0014 Float32 LSW
    uint16_t sine_cycles;            // 0x0015 uint16 (0: continuous)
} mb_holding_regs_t;

typedef struct {
    uint16_t pos_hi;                 // 0x0000 Float32 MSW
    uint16_t pos_lo;                 // 0x0001 Float32 LSW
    uint16_t vel_hi;                 // 0x0002 Float32 MSW
    uint16_t vel_lo;                 // 0x0003 Float32 LSW
    uint16_t duty_hi;                // 0x0004 Float32 MSW
    uint16_t duty_lo;                // 0x0005 Float32 LSW
    uint16_t state;                  // 0x0006 uint16
    uint16_t burst_status;           // 0x0007 uint16
    uint16_t burst_sample_count;     // 0x0008 uint16
    uint16_t sample_time_hi;         // 0x0009 uint32 MSW
    uint16_t sample_time_lo;         // 0x000A uint32 LSW
    uint16_t sample_pos_hi;          // 0x000B Float32 MSW
    uint16_t sample_pos_lo;          // 0x000C Float32 LSW
    uint16_t sample_vel_hi;          // 0x000D Float32 MSW
    uint16_t sample_vel_lo;          // 0x000E Float32 LSW
    uint16_t sample_duty_hi;         // 0x000F Float32 MSW
    uint16_t sample_duty_lo;         // 0x0010 Float32 LSW
} mb_input_regs_t;

typedef struct {
    mb_holding_regs_t holding;
    mb_input_regs_t input;
    uint8_t discrete_inputs;
    uint8_t coils;
} mb_reg_bank_t;

void mb_float_to_regs(float src, uint16_t *hi, uint16_t *lo);
float mb_regs_to_float(uint16_t hi, uint16_t lo);

void mb_reg_bank_init(mb_reg_bank_t *bank);
uint16_t mb_reg_bank_pop_command(void *ctx);
bool mb_reg_bank_pop_remote_emergency(void *ctx);
bool mb_reg_bank_pop_remote_start(void *ctx);
float mb_reg_bank_get_setpoint(void *ctx);
void mb_reg_bank_get_pid_gains(void *ctx, float *kp, float *ki, float *kd);
void mb_reg_bank_get_open_loop_config(void *ctx, float *pwm_pct, uint16_t *mode, float *coast_pos_mm);
void mb_reg_bank_get_sine_config(void *ctx, float *center_mm, float *amp_mm, float *freq_hz, uint16_t *cycles);
void mb_reg_bank_set_setpoint_readback(void *ctx, float setpoint_mm);
uint16_t mb_reg_bank_get_burst_read_index(void *ctx);
void mb_reg_bank_set_telemetry(void *ctx, float pos_mm, float vel_mm_s, float duty_pct,
                               uint16_t state, uint8_t discrete_bits, bool led_on);
void mb_reg_bank_set_burst_sample(void *ctx, uint16_t status, uint16_t count,
                                  uint32_t time_ms, float pos_mm, float vel_mm_s, float duty_pct);

#ifdef __cplusplus
}
#endif

#endif // DRIVER_MODBUS_REGS_H
