#ifndef USART_H
#define USART_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct usart_s {
    uint32_t baudrate;
    size_t rx_buf_size;
    size_t tx_buf_size;
    bool is_initialized;

    // Object methods (Padrão A)
    esp_err_t (*init)(struct usart_s *self);
    int (*read)(struct usart_s *self, uint8_t *buf, size_t max_len, uint32_t timeout_ms);
    int (*write)(struct usart_s *self, const uint8_t *buf, size_t len, uint32_t timeout_ms);
} usart_t;

void usart_create(usart_t *self, uint32_t baudrate);

#ifdef __cplusplus
}
#endif

#endif // USART_H
