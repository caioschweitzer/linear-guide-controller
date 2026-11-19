#include "usart.h"
#include "driver/usb_serial_jtag.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"

static esp_err_t usart_init_impl(usart_t *self) {
    if (!self) return ESP_ERR_INVALID_ARG;

    // Suppress ASCII log pollution on binary Modbus RTU serial stream
    esp_log_level_set("*", ESP_LOG_NONE);

    usb_serial_jtag_driver_config_t usj_config = {
        .tx_buffer_size = self->tx_buf_size,
        .rx_buffer_size = self->rx_buf_size,
    };

    esp_err_t err = usb_serial_jtag_driver_install(&usj_config);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }

    self->is_initialized = true;
    return ESP_OK;
}

static int usart_read_impl(usart_t *self, uint8_t *buf, size_t max_len, uint32_t timeout_ms) {
    if (!self || !self->is_initialized || !buf || max_len == 0) return 0;
    return usb_serial_jtag_read_bytes(buf, max_len, pdMS_TO_TICKS(timeout_ms));
}

static int usart_write_impl(usart_t *self, const uint8_t *buf, size_t len, uint32_t timeout_ms) {
    if (!self || !self->is_initialized || !buf || len == 0) return 0;
    return usb_serial_jtag_write_bytes(buf, len, pdMS_TO_TICKS(timeout_ms));
}

void usart_create(usart_t *self, uint32_t baudrate) {
    if (!self) return;
    self->baudrate = baudrate;
    self->rx_buf_size = 1024;
    self->tx_buf_size = 1024;
    self->is_initialized = false;

    self->init = usart_init_impl;
    self->read = usart_read_impl;
    self->write = usart_write_impl;
}
