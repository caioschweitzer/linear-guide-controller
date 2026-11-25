#include "modbus.h"
#include <math.h>
#include <string.h>

static void float_to_regs(float src, uint16_t *hi, uint16_t *lo) {
    uint32_t val = 0;
    memcpy(&val, &src, sizeof(float));
    *hi = (uint16_t)((val >> 16) & 0xFFFF);
    *lo = (uint16_t)(val & 0xFFFF);
}

static float regs_to_float(uint16_t hi, uint16_t lo) {
    uint32_t val = ((uint32_t)hi << 16) | (uint32_t)lo;
    float result = 0.0f;
    memcpy(&result, &val, sizeof(float));
    return result;
}

static uint16_t modbus_crc16(const uint8_t *buffer, uint16_t length) {
    uint16_t crc = 0xFFFF;
    for (uint16_t i = 0; i < length; i++) {
        crc ^= (uint16_t)buffer[i];
        for (int j = 0; j < 8; j++) {
            if (crc & 0x0001) {
                crc = (crc >> 1) ^ 0xA001;
            } else {
                crc >>= 1;
            }
        }
    }
    return crc;
}

static size_t modbus_process_frame(modbus_t *self, const uint8_t *req, size_t req_len, uint8_t *resp, size_t max_resp) {
    if (req_len < 4) return 0;

    uint8_t slave_id = req[0];
    if (slave_id != self->slave_id) return 0;

    uint8_t fc = req[1];
    size_t expected_len = 0;
    switch (fc) {
        case 0x01:
        case 0x02:
        case 0x03:
        case 0x04:
        case 0x05:
        case 0x06:
            expected_len = 8;
            break;
        case 0x10:
            if (req_len < 7) return 0;
            expected_len = 7 + (size_t)req[6] + 2;
            break;
        default:
            return 0;
    }

    if (req_len < expected_len) return 0;

    uint16_t expected_crc = ((uint16_t)req[expected_len - 1] << 8) | req[expected_len - 2];
    uint16_t calc_crc = modbus_crc16(req, (uint16_t)(expected_len - 2));
    if (calc_crc != expected_crc) return 0;

    size_t resp_len = 0;

    switch (fc) {
        case 0x01: { // Read Coils
            uint16_t start_addr = ((uint16_t)req[2] << 8) | req[3];
            uint16_t quantity = ((uint16_t)req[4] << 8) | req[5];
            if (start_addr >= MB_COIL_REG_COUNT || quantity == 0 || (start_addr + quantity) > 16) {
                resp[0] = slave_id;
                resp[1] = fc | 0x80;
                resp[2] = 0x02;
                resp_len = 3;
                break;
            }
            resp[0] = slave_id;
            resp[1] = fc;
            resp[2] = (uint8_t)((quantity + 7) / 8);
            resp[3] = (uint8_t)((self->coils >> start_addr) & ((1U << quantity) - 1U));
            resp_len = 4;
            break;
        }

        case 0x02: { // Read Discrete Inputs
            uint16_t start_addr = ((uint16_t)req[2] << 8) | req[3];
            uint16_t quantity = ((uint16_t)req[4] << 8) | req[5];
            if (start_addr >= MB_DISCRETE_REG_COUNT || quantity == 0 || (start_addr + quantity) > 16) {
                resp[0] = slave_id;
                resp[1] = fc | 0x80;
                resp[2] = 0x02;
                resp_len = 3;
                break;
            }
            resp[0] = slave_id;
            resp[1] = fc;
            resp[2] = (uint8_t)((quantity + 7) / 8);
            resp[3] = (uint8_t)((self->discrete_inputs >> start_addr) & ((1U << quantity) - 1U));
            resp_len = 4;
            break;
        }

        case 0x03: { // Read Holding Registers
            uint16_t start_addr = ((uint16_t)req[2] << 8) | req[3];
            uint16_t quantity = ((uint16_t)req[4] << 8) | req[5];
            size_t total_regs = sizeof(self->holding) / sizeof(uint16_t);
            if ((start_addr + quantity) > total_regs || quantity == 0) {
                resp[0] = slave_id;
                resp[1] = fc | 0x80;
                resp[2] = 0x02;
                resp_len = 3;
                break;
            }
            resp[0] = slave_id;
            resp[1] = fc;
            resp[2] = (uint8_t)(quantity * 2);
            const uint16_t *reg_ptr = (const uint16_t *)&self->holding;
            for (uint16_t i = 0; i < quantity; i++) {
                uint16_t val = reg_ptr[start_addr + i];
                resp[3 + i * 2] = (uint8_t)((val >> 8) & 0xFF);
                resp[4 + i * 2] = (uint8_t)(val & 0xFF);
            }
            resp_len = 3 + (size_t)quantity * 2;
            break;
        }

        case 0x04: { // Read Input Registers
            uint16_t start_addr = ((uint16_t)req[2] << 8) | req[3];
            uint16_t quantity = ((uint16_t)req[4] << 8) | req[5];
            size_t total_regs = sizeof(self->input) / sizeof(uint16_t);
            if ((start_addr + quantity) > total_regs || quantity == 0) {
                resp[0] = slave_id;
                resp[1] = fc | 0x80;
                resp[2] = 0x02;
                resp_len = 3;
                break;
            }
            resp[0] = slave_id;
            resp[1] = fc;
            resp[2] = (uint8_t)(quantity * 2);
            const uint16_t *reg_ptr = (const uint16_t *)&self->input;
            for (uint16_t i = 0; i < quantity; i++) {
                uint16_t val = reg_ptr[start_addr + i];
                resp[3 + i * 2] = (uint8_t)((val >> 8) & 0xFF);
                resp[4 + i * 2] = (uint8_t)(val & 0xFF);
            }
            resp_len = 3 + (size_t)quantity * 2;
            break;
        }

        case 0x05: { // Write Single Coil
            uint16_t coil_addr = ((uint16_t)req[2] << 8) | req[3];
            uint16_t val = ((uint16_t)req[4] << 8) | req[5];
            if (coil_addr >= MB_COIL_REG_COUNT) {
                resp[0] = slave_id;
                resp[1] = fc | 0x80;
                resp[2] = 0x02;
                resp_len = 3;
                break;
            }
            if (val == 0xFF00) {
                self->coils |= (uint8_t)(1U << coil_addr);
            } else if (val == 0x0000) {
                self->coils &= (uint8_t)~(1U << coil_addr);
            }
            memcpy(resp, req, 6);
            resp_len = 6;
            break;
        }

        case 0x06: { // Write Single Register
            uint16_t reg_addr = ((uint16_t)req[2] << 8) | req[3];
            uint16_t val = ((uint16_t)req[4] << 8) | req[5];
            size_t total_regs = sizeof(self->holding) / sizeof(uint16_t);
            if (reg_addr >= total_regs) {
                resp[0] = slave_id;
                resp[1] = fc | 0x80;
                resp[2] = 0x02;
                resp_len = 3;
                break;
            }
            uint16_t *reg_ptr = (uint16_t *)&self->holding;
            reg_ptr[reg_addr] = val;
            memcpy(resp, req, 6);
            resp_len = 6;
            break;
        }

        case 0x10: { // Write Multiple Registers
            uint16_t start_addr = ((uint16_t)req[2] << 8) | req[3];
            uint16_t quantity = ((uint16_t)req[4] << 8) | req[5];
            uint8_t byte_count = req[6];
            size_t total_regs = sizeof(self->holding) / sizeof(uint16_t);
            if ((start_addr + quantity) > total_regs || quantity == 0 || byte_count != (uint8_t)(quantity * 2)) {
                resp[0] = slave_id;
                resp[1] = fc | 0x80;
                resp[2] = 0x02;
                resp_len = 3;
                break;
            }
            uint16_t *reg_ptr = (uint16_t *)&self->holding;
            for (uint16_t i = 0; i < quantity; i++) {
                reg_ptr[start_addr + i] = ((uint16_t)req[7 + i * 2] << 8) | req[8 + i * 2];
            }
            memcpy(resp, req, 6);
            resp_len = 6;
            break;
        }

        default:
            return 0;
    }

    if (resp_len > 0 && (resp_len + 2) <= max_resp) {
        uint16_t crc = modbus_crc16(resp, (uint16_t)resp_len);
        resp[resp_len++] = (uint8_t)(crc & 0xFF);
        resp[resp_len++] = (uint8_t)((crc >> 8) & 0xFF);
        return resp_len;
    }
    return 0;
}

static esp_err_t modbus_init_impl(modbus_t *self) {
    if (!self) return ESP_ERR_INVALID_ARG;

    memset(&self->holding, 0, sizeof(self->holding));
    memset(&self->input, 0, sizeof(self->input));
    self->discrete_inputs = 0;
    self->coils = 0;
    self->rx_len = 0;

    float_to_regs(0.0f, &self->holding.setpoint_hi, &self->holding.setpoint_lo);
    self->holding.command = MB_CMD_NONE;
    float_to_regs(2.0f, &self->holding.kp_hi, &self->holding.kp_lo);
    float_to_regs(0.5f, &self->holding.ki_hi, &self->holding.ki_lo);
    float_to_regs(0.05f, &self->holding.kd_hi, &self->holding.kd_lo);
    self->holding.burst_read_index = 0;
    float_to_regs(100.0f, &self->holding.open_loop_pwm_hi, &self->holding.open_loop_pwm_lo);
    self->holding.open_loop_mode = 0;
    float_to_regs(400.0f, &self->holding.open_loop_coast_pos_hi, &self->holding.open_loop_coast_pos_lo);
    float_to_regs(250.0f, &self->holding.sine_center_hi, &self->holding.sine_center_lo);
    float_to_regs(100.0f, &self->holding.sine_amp_hi, &self->holding.sine_amp_lo);
    float_to_regs(0.25f, &self->holding.sine_freq_hi, &self->holding.sine_freq_lo);
    self->holding.sine_cycles = 0;

    esp_err_t err = self->usart.init(&self->usart);
    if (err == ESP_OK) {
        self->is_initialized = true;
    }
    return err;
}

static bool modbus_poll_impl(modbus_t *self, uint32_t timeout_ms) {
    if (!self || !self->is_initialized) return false;

    int n = self->usart.read(&self->usart, self->rx_buf + self->rx_len, sizeof(self->rx_buf) - self->rx_len, timeout_ms);
    if (n > 0) {
        self->rx_len += (size_t)n;
        size_t resp_len = modbus_process_frame(self, self->rx_buf, self->rx_len, self->tx_buf, sizeof(self->tx_buf));
        if (resp_len > 0) {
            self->usart.write(&self->usart, self->tx_buf, resp_len, 100);
            self->rx_len = 0;
            return true;
        } else if (self->rx_len >= sizeof(self->rx_buf)) {
            self->rx_len = 0;
        }
    } else if (self->rx_len > 0) {
        size_t resp_len = modbus_process_frame(self, self->rx_buf, self->rx_len, self->tx_buf, sizeof(self->tx_buf));
        if (resp_len > 0) {
            self->usart.write(&self->usart, self->tx_buf, resp_len, 100);
            self->rx_len = 0;
            return true;
        }
        self->rx_len = 0;
    }

    return false;
}

static uint16_t modbus_pop_command_impl(modbus_t *self) {
    if (!self) return MB_CMD_NONE;
    uint16_t cmd = self->holding.command;
    if (cmd != MB_CMD_NONE) {
        self->holding.command = MB_CMD_NONE;
    }
    return cmd;
}

static bool modbus_pop_remote_emergency_impl(modbus_t *self) {
    if (!self) return false;
    if (self->coils & (1U << 1)) {
        self->coils &= (uint8_t)~(1U << 1);
        return true;
    }
    return false;
}

static bool modbus_pop_remote_start_impl(modbus_t *self) {
    if (!self) return false;
    if (self->coils & (1U << 2)) {
        self->coils &= (uint8_t)~(1U << 2);
        return true;
    }
    return false;
}

static float modbus_get_setpoint_impl(modbus_t *self) {
    if (!self) return 0.0f;
    float sp = regs_to_float(self->holding.setpoint_hi, self->holding.setpoint_lo);
    if (isnan(sp) || isinf(sp)) return 0.0f;
    return sp;
}

static void modbus_get_pid_gains_impl(modbus_t *self, float *kp, float *ki, float *kd) {
    if (!self) return;
    float p = regs_to_float(self->holding.kp_hi, self->holding.kp_lo);
    float i = regs_to_float(self->holding.ki_hi, self->holding.ki_lo);
    float d = regs_to_float(self->holding.kd_hi, self->holding.kd_lo);

    if (kp && !isnan(p) && !isinf(p) && p >= 0.0f) *kp = p;
    if (ki && !isnan(i) && !isinf(i) && i >= 0.0f) *ki = i;
    if (kd && !isnan(d) && !isinf(d) && d >= 0.0f) *kd = d;
}

static void modbus_get_open_loop_config_impl(modbus_t *self, float *pwm_pct, uint16_t *mode, float *coast_pos_mm) {
    if (!self) return;

    float pwm = regs_to_float(self->holding.open_loop_pwm_hi, self->holding.open_loop_pwm_lo);
    if (isnan(pwm) || isinf(pwm)) pwm = 100.0f;
    else if (pwm < 1.0f) pwm = 1.0f;
    else if (pwm > 100.0f) pwm = 100.0f;
    float_to_regs(pwm, &self->holding.open_loop_pwm_hi, &self->holding.open_loop_pwm_lo);

    uint16_t m = (self->holding.open_loop_mode == 1) ? 1 : 0;
    self->holding.open_loop_mode = m;

    float coast_pos = regs_to_float(self->holding.open_loop_coast_pos_hi, self->holding.open_loop_coast_pos_lo);
    if (isnan(coast_pos) || isinf(coast_pos)) coast_pos = 400.0f;
    else if (coast_pos < 50.0f) coast_pos = 50.0f;
    else if (coast_pos > 536.0f) coast_pos = 536.0f;
    float_to_regs(coast_pos, &self->holding.open_loop_coast_pos_hi, &self->holding.open_loop_coast_pos_lo);

    if (pwm_pct) *pwm_pct = pwm;
    if (mode) *mode = m;
    if (coast_pos_mm) *coast_pos_mm = coast_pos;
}

static void modbus_get_sine_config_impl(modbus_t *self, float *center_mm, float *amp_mm, float *freq_hz, uint16_t *cycles) {
    if (!self) return;
    float center = regs_to_float(self->holding.sine_center_hi, self->holding.sine_center_lo);
    float amp = regs_to_float(self->holding.sine_amp_hi, self->holding.sine_amp_lo);
    float freq = regs_to_float(self->holding.sine_freq_hi, self->holding.sine_freq_lo);
    if (isnan(center) || isinf(center) || center < 0.0f) center = 0.0f;
    if (center > 670.0f) center = 670.0f;
    if (isnan(amp) || isinf(amp) || amp < 0.0f) amp = 0.0f;
    if (amp > 335.0f) amp = 335.0f;
    if (isnan(freq) || isinf(freq) || freq <= 0.0f) freq = 0.25f;
    if (freq > 10.0f) freq = 10.0f;
    if (center_mm) *center_mm = center;
    if (amp_mm) *amp_mm = amp;
    if (freq_hz) *freq_hz = freq;
    if (cycles) *cycles = self->holding.sine_cycles;
}

static void modbus_set_setpoint_readback_impl(modbus_t *self, float setpoint_mm) {
    if (!self) return;
    float_to_regs(setpoint_mm, &self->holding.setpoint_hi, &self->holding.setpoint_lo);
}

static uint16_t modbus_get_burst_read_index_impl(modbus_t *self) {
    if (!self) return 0;
    return self->holding.burst_read_index;
}

static void modbus_set_telemetry_impl(modbus_t *self, float pos_mm, float vel_mm_s, float duty_pct,
                                          uint16_t state, uint8_t discrete_bits, bool led_on) {
    if (!self) return;
    float_to_regs(pos_mm, &self->input.pos_hi, &self->input.pos_lo);
    float_to_regs(vel_mm_s, &self->input.vel_hi, &self->input.vel_lo);
    float_to_regs(duty_pct, &self->input.duty_hi, &self->input.duty_lo);
    self->input.state = state;
    self->discrete_inputs = discrete_bits;
    if (led_on) {
        self->coils |= (1U << 0);
    } else {
        self->coils &= (uint8_t)~(1U << 0);
    }
}

static void modbus_set_burst_sample_impl(modbus_t *self, uint16_t status, uint16_t count,
                                             uint32_t time_ms, float pos_mm, float vel_mm_s, float duty_pct) {
    if (!self) return;
    self->input.burst_status = status;
    self->input.burst_sample_count = count;
    self->input.sample_time_hi = (uint16_t)((time_ms >> 16) & 0xFFFF);
    self->input.sample_time_lo = (uint16_t)(time_ms & 0xFFFF);
    float_to_regs(pos_mm, &self->input.sample_pos_hi, &self->input.sample_pos_lo);
    float_to_regs(vel_mm_s, &self->input.sample_vel_hi, &self->input.sample_vel_lo);
    float_to_regs(duty_pct, &self->input.sample_duty_hi, &self->input.sample_duty_lo);
}

void modbus_create(modbus_t *self, uint8_t slave_id, uint32_t baudrate) {
    if (!self) return;
    usart_create(&self->usart, baudrate);
    self->slave_id = slave_id;
    self->rx_len = 0;
    self->is_initialized = false;

    self->init = modbus_init_impl;
    self->poll = modbus_poll_impl;
    self->pop_command = modbus_pop_command_impl;
    self->pop_remote_emergency = modbus_pop_remote_emergency_impl;
    self->pop_remote_start = modbus_pop_remote_start_impl;
    self->get_setpoint = modbus_get_setpoint_impl;
    self->get_pid_gains = modbus_get_pid_gains_impl;
    self->get_open_loop_config = modbus_get_open_loop_config_impl;
    self->get_sine_config = modbus_get_sine_config_impl;
    self->set_setpoint_readback = modbus_set_setpoint_readback_impl;
    self->get_burst_read_index = modbus_get_burst_read_index_impl;
    self->set_telemetry = modbus_set_telemetry_impl;
    self->set_burst_sample = modbus_set_burst_sample_impl;
}
