#include "modbus_tcp.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "mbcontroller.h"

static const char *TAG = "MODBUS_TCP";

static esp_err_t modbus_tcp_init_impl(void *ctx) {
    modbus_tcp_t *self = (modbus_tcp_t *)ctx;
    if (!self || !self->netif) return ESP_ERR_INVALID_ARG;
    if (self->is_initialized) return ESP_OK;

    mb_reg_bank_init(&self->regs);

    mb_communication_info_t comm_info = {
        .tcp_opts = {
            .port = self->tcp_port,
            .mode = MB_TCP,
            .addr_type = MB_IPV4,
            .ip_addr_table = NULL,
            .ip_netif_ptr = self->netif,
            .uid = self->slave_id,
        }
    };

    esp_err_t err = mbc_slave_create_tcp(&comm_info, &self->mbc_handle);
    if (err != ESP_OK) return err;

    mb_register_area_descriptor_t reg_holding = {
        .type = MB_PARAM_HOLDING,
        .start_offset = 0x0000,
        .address = (void *)&self->regs.holding,
        .size = sizeof(self->regs.holding),
    };
    err = mbc_slave_set_descriptor(self->mbc_handle, reg_holding);
    if (err != ESP_OK) return err;

    mb_register_area_descriptor_t reg_input = {
        .type = MB_PARAM_INPUT,
        .start_offset = 0x0000,
        .address = (void *)&self->regs.input,
        .size = sizeof(self->regs.input),
    };
    err = mbc_slave_set_descriptor(self->mbc_handle, reg_input);
    if (err != ESP_OK) return err;

    mb_register_area_descriptor_t reg_discrete = {
        .type = MB_PARAM_DISCRETE,
        .start_offset = 0x0000,
        .address = (void *)&self->regs.discrete_inputs,
        .size = sizeof(self->regs.discrete_inputs),
    };
    err = mbc_slave_set_descriptor(self->mbc_handle, reg_discrete);
    if (err != ESP_OK) return err;

    mb_register_area_descriptor_t reg_coil = {
        .type = MB_PARAM_COIL,
        .start_offset = 0x0000,
        .address = (void *)&self->regs.coils,
        .size = sizeof(self->regs.coils),
    };
    err = mbc_slave_set_descriptor(self->mbc_handle, reg_coil);
    if (err != ESP_OK) return err;

    err = mbc_slave_start(self->mbc_handle);
    if (err == ESP_OK) {
        self->is_initialized = true;
        ESP_LOGI(TAG, "Modbus TCP slave started on port %u (Slave ID %u)",
                 (unsigned)self->tcp_port, (unsigned)self->slave_id);
    }
    return err;
}

static bool modbus_tcp_poll_impl(void *ctx, uint32_t timeout_ms) {
    modbus_tcp_t *self = (modbus_tcp_t *)ctx;
    if (!self || !self->is_initialized) return false;

    // esp-modbus runs its TCP/LwIP server asynchronously; pace Core 0 loop cleanly
    if (timeout_ms > 0) {
        vTaskDelay(pdMS_TO_TICKS(timeout_ms));
    }
    return true;
}

void modbus_tcp_create(modbus_tcp_t *self, esp_netif_t *netif, uint8_t slave_id, uint16_t tcp_port) {
    if (!self) return;
    memset(self, 0, sizeof(*self));

    self->netif = netif;
    self->slave_id = slave_id;
    self->tcp_port = tcp_port;
    mb_reg_bank_init(&self->regs);

    modbus_if_bind_bank(&self->iface, self, &self->regs,
                        modbus_tcp_init_impl, modbus_tcp_poll_impl);
}
