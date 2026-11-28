#ifndef BOTAO_H
#define BOTAO_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "dio.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct botao_s {
    dio_t dio;
    bool active_high;
    bool is_initialized;

    // Object methods (Padrão A)
    esp_err_t (*init)(struct botao_s *self);
    bool (*is_pressed)(struct botao_s *self);
    esp_err_t (*attach_isr)(struct botao_s *self, dio_isr_cb_t cb, void *ctx);
} botao_t;

void botao_create(botao_t *self, int pin, bool active_high, dio_pull_t pull, dio_intr_t intr);

#ifdef __cplusplus
}
#endif

#endif // BOTAO_H
