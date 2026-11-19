#include "botao.h"

static esp_err_t botao_init_impl(botao_t *self) {
    if (!self) return ESP_ERR_INVALID_ARG;
    esp_err_t err = self->dio.init(&self->dio);
    if (err == ESP_OK) {
        self->is_initialized = true;
    }
    return err;
}

static bool botao_is_pressed_impl(botao_t *self) {
    if (!self) return false;
    bool level = self->dio.read(&self->dio);
    return self->active_high ? level : !level;
}

static esp_err_t botao_attach_isr_impl(botao_t *self, dio_isr_cb_t cb, void *ctx) {
    if (!self) return ESP_ERR_INVALID_ARG;
    return self->dio.attach_isr(&self->dio, cb, ctx);
}

void botao_create(botao_t *self, int pin, bool active_high, dio_pull_t pull, dio_intr_t intr) {
    if (!self) return;
    dio_create(&self->dio, pin, DIO_INPUT, pull, intr);
    self->active_high = active_high;
    self->is_initialized = false;

    self->init = botao_init_impl;
    self->is_pressed = botao_is_pressed_impl;
    self->attach_isr = botao_attach_isr_impl;
}
