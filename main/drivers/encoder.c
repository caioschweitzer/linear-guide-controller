#include "encoder.h"

static esp_err_t encoder_init_impl(encoder_t *self) {
    if (!self) return ESP_ERR_INVALID_ARG;
    esp_err_t err = self->pcnt.init(&self->pcnt);
    if (err != ESP_OK) return err;
    self->is_initialized = true;
    return ESP_OK;
}

static int32_t encoder_get_pulses_impl(encoder_t *self) {
    if (!self || !self->is_initialized) return 0;
    int32_t raw = self->pcnt.get_count(&self->pcnt);
    return (raw - self->zero_offset) * (int32_t)self->direction_sign;
}

static esp_err_t encoder_reset_impl(encoder_t *self) {
    if (!self || !self->is_initialized) return ESP_ERR_INVALID_STATE;
    self->zero_offset = 0;
    return self->pcnt.clear(&self->pcnt);
}

void encoder_create(encoder_t *self, int gpio_a, int gpio_b, uint32_t max_glitch_ns, int8_t direction_sign) {
    if (!self) return;
    pcnt_create(&self->pcnt, gpio_a, gpio_b, max_glitch_ns);
    self->direction_sign = (direction_sign < 0) ? -1 : 1;
    self->zero_offset = 0;
    self->is_initialized = false;

    self->init = encoder_init_impl;
    self->get_pulses = encoder_get_pulses_impl;
    self->reset = encoder_reset_impl;
}
