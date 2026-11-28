#include "led.h"

static esp_err_t led_init_impl(led_t *self) {
    if (!self) return ESP_ERR_INVALID_ARG;
    esp_err_t err = self->dio.init(&self->dio);
    if (err == ESP_OK) {
        self->dio.write(&self->dio, false);
        self->state = false;
        self->is_initialized = true;
    }
    return err;
}

static void led_set_impl(led_t *self, bool on) {
    if (!self) return;
    self->state = on;
    self->dio.write(&self->dio, on);
}

static void led_toggle_impl(led_t *self) {
    if (!self) return;
    self->state = !self->state;
    self->dio.write(&self->dio, self->state);
}

static void led_update_blink_impl(led_t *self, uint32_t period_ms, uint32_t now_ms) {
    if (!self) return;
    if (period_ms == 0) {
        led_set_impl(self, true);
        return;
    }
    if ((now_ms - self->last_toggle_ms) >= period_ms) {
        self->last_toggle_ms = now_ms;
        led_toggle_impl(self);
    }
}

void led_create(led_t *self, int pin) {
    if (!self) return;
    dio_create(&self->dio, pin, DIO_OUTPUT, DIO_PULL_DOWN, DIO_INTR_NONE);
    self->state = false;
    self->last_toggle_ms = 0;
    self->is_initialized = false;

    self->init = led_init_impl;
    self->set = led_set_impl;
    self->toggle = led_toggle_impl;
    self->update_blink = led_update_blink_impl;
}
