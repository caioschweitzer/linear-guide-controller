#ifndef DIO_H
#define DIO_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "driver/gpio.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    DIO_INPUT = 0,
    DIO_OUTPUT = 1
} dio_dir_t;

typedef enum {
    DIO_PULL_NONE = 0,
    DIO_PULL_UP = 1,
    DIO_PULL_DOWN = 2
} dio_pull_t;

typedef enum {
    DIO_INTR_NONE = 0,
    DIO_INTR_RISING = 1,
    DIO_INTR_FALLING = 2,
    DIO_INTR_ANYEDGE = 3
} dio_intr_t;

typedef void (*dio_isr_cb_t)(void *ctx);

typedef struct dio_s {
    int pin;
    dio_dir_t dir;
    dio_pull_t pull;
    dio_intr_t intr;
    bool current_output;
    bool is_initialized;

    // Object methods (Padrão A: direct function pointers in struct)
    esp_err_t (*init)(struct dio_s *self);
    bool (*read)(struct dio_s *self);
    void (*write)(struct dio_s *self, bool level);
    void (*toggle)(struct dio_s *self);
    esp_err_t (*attach_isr)(struct dio_s *self, dio_isr_cb_t cb, void *ctx);
} dio_t;

void dio_create(dio_t *self, int pin, dio_dir_t dir, dio_pull_t pull, dio_intr_t intr);

#ifdef __cplusplus
}
#endif

#endif // DIO_H
