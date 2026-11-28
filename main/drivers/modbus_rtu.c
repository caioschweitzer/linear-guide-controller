#include "modbus_rtu.h"
#include <string.h>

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

static size_t modbus_rtu_process_frame(modbus_rtu_t *self, const uint8_t *req, size_t req_len,
                                       uint8_t *resp, size_t max_resp) {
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
            resp[3] = (uint8_t)((self->regs.coils >> start_addr) & ((1U << quantity) - 1U));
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
            resp[3] = (uint8_t)((self->regs.discrete_inputs >> start_addr) & ((1U << quantity) - 1U));
            resp_len = 4;
            break;
        }

        case 0x03: { // Read Holding Registers
            uint16_t start_addr = ((uint16_t)req[2] << 8) | req[3];
            uint16_t quantity = ((uint16_t)req[4] << 8) | req[5];
            size_t total_regs = sizeof(self->regs.holding) / sizeof(uint16_t);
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
            const uint16_t *reg_ptr = (const uint16_t *)&self->regs.holding;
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
            size_t total_regs = sizeof(self->regs.input) / sizeof(uint16_t);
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
            const uint16_t *reg_ptr = (const uint16_t *)&self->regs.input;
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
                self->regs.coils |= (uint8_t)(1U << coil_addr);
            } else if (val == 0x0000) {
                self->regs.coils &= (uint8_t)~(1U << coil_addr);
            }
            memcpy(resp, req, 6);
            resp_len = 6;
            break;
        }

        case 0x06: { // Write Single Register
            uint16_t reg_addr = ((uint16_t)req[2] << 8) | req[3];
            uint16_t val = ((uint16_t)req[4] << 8) | req[5];
            size_t total_regs = sizeof(self->regs.holding) / sizeof(uint16_t);
            if (reg_addr >= total_regs) {
                resp[0] = slave_id;
                resp[1] = fc | 0x80;
                resp[2] = 0x02;
                resp_len = 3;
                break;
            }
            uint16_t *reg_ptr = (uint16_t *)&self->regs.holding;
            reg_ptr[reg_addr] = val;
            memcpy(resp, req, 6);
            resp_len = 6;
            break;
        }

        case 0x10: { // Write Multiple Registers
            uint16_t start_addr = ((uint16_t)req[2] << 8) | req[3];
            uint16_t quantity = ((uint16_t)req[4] << 8) | req[5];
            uint8_t byte_count = req[6];
            size_t total_regs = sizeof(self->regs.holding) / sizeof(uint16_t);
            if ((start_addr + quantity) > total_regs || quantity == 0 || byte_count != (uint8_t)(quantity * 2)) {
                resp[0] = slave_id;
                resp[1] = fc | 0x80;
                resp[2] = 0x02;
                resp_len = 3;
                break;
            }
            uint16_t *reg_ptr = (uint16_t *)&self->regs.holding;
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

static esp_err_t modbus_rtu_init_impl(void *ctx) {
    modbus_rtu_t *self = (modbus_rtu_t *)ctx;
    if (!self) return ESP_ERR_INVALID_ARG;

    mb_reg_bank_init(&self->regs);
    self->rx_len = 0;

    esp_err_t err = self->usart.init(&self->usart);
    if (err == ESP_OK) {
        self->is_initialized = true;
    }
    return err;
}

static bool modbus_rtu_poll_impl(void *ctx, uint32_t timeout_ms) {
    modbus_rtu_t *self = (modbus_rtu_t *)ctx;
    if (!self || !self->is_initialized) return false;

    int n = self->usart.read(&self->usart, self->rx_buf + self->rx_len,
                             sizeof(self->rx_buf) - self->rx_len, timeout_ms);
    if (n > 0) {
        self->rx_len += (size_t)n;
        size_t resp_len = modbus_rtu_process_frame(self, self->rx_buf, self->rx_len,
                                                   self->tx_buf, sizeof(self->tx_buf));
        if (resp_len > 0) {
            self->usart.write(&self->usart, self->tx_buf, resp_len, 100);
            self->rx_len = 0;
            return true;
        } else if (self->rx_len >= sizeof(self->rx_buf)) {
            self->rx_len = 0;
        }
    } else if (self->rx_len > 0) {
        size_t resp_len = modbus_rtu_process_frame(self, self->rx_buf, self->rx_len,
                                                   self->tx_buf, sizeof(self->tx_buf));
        if (resp_len > 0) {
            self->usart.write(&self->usart, self->tx_buf, resp_len, 100);
            self->rx_len = 0;
            return true;
        }
        self->rx_len = 0;
    }

    return false;
}

void modbus_rtu_create(modbus_rtu_t *self, uint8_t slave_id, uint32_t baudrate) {
    if (!self) return;
    memset(self, 0, sizeof(*self));

    usart_create(&self->usart, baudrate);
    self->slave_id = slave_id;
    mb_reg_bank_init(&self->regs);

    modbus_if_bind_bank(&self->iface, self, &self->regs,
                        modbus_rtu_init_impl, modbus_rtu_poll_impl);
}
