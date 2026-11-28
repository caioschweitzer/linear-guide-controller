#include "dio.h"
#include "esp_attr.h"

static bool s_isr_service_installed = false;

static esp_err_t dio_init_impl(dio_t *self) {
    if (!self) return ESP_ERR_INVALID_ARG;

    gpio_int_type_t intr_type = GPIO_INTR_DISABLE;
    if (self->intr == DIO_INTR_RISING) intr_type = GPIO_INTR_POSEDGE;
    else if (self->intr == DIO_INTR_FALLING) intr_type = GPIO_INTR_NEGEDGE;
    else if (self->intr == DIO_INTR_ANYEDGE) intr_type = GPIO_INTR_ANYEDGE;

    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << self->pin),
        .mode = (self->dir == DIO_OUTPUT) ? GPIO_MODE_OUTPUT : GPIO_MODE_INPUT,
        .pull_up_en = (self->pull == DIO_PULL_UP) ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = (self->pull == DIO_PULL_DOWN) ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE,
        .intr_type = intr_type,
    };

    esp_err_t err = gpio_config(&io_conf);
    if (err != ESP_OK) return err;

    if (self->dir == DIO_OUTPUT) {
        gpio_set_level((gpio_num_t)self->pin, self->current_output ? 1 : 0);
    }

    self->is_initialized = true;
    return ESP_OK;
}

static bool dio_read_impl(dio_t *self) {
    if (!self) return false;
    return (gpio_get_level((gpio_num_t)self->pin) != 0);
}

static void dio_write_impl(dio_t *self, bool level) {
    if (!self) return;
    self->current_output = level;
    gpio_set_level((gpio_num_t)self->pin, level ? 1 : 0);
}

static void dio_toggle_impl(dio_t *self) {
    if (!self) return;
    self->current_output = !self->current_output;
    gpio_set_level((gpio_num_t)self->pin, self->current_output ? 1 : 0);
}

static esp_err_t dio_attach_isr_impl(dio_t *self, dio_isr_cb_t cb, void *ctx) {
    if (!self || !cb) return ESP_ERR_INVALID_ARG;

    if (!s_isr_service_installed) {
        esp_err_t err = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
            return err;
        }
        s_isr_service_installed = true;
    }

    return gpio_isr_handler_add((gpio_num_t)self->pin, (gpio_isr_t)cb, ctx);
}

void dio_create(dio_t *self, int pin, dio_dir_t dir, dio_pull_t pull, dio_intr_t intr) {
    if (!self) return;
    self->pin = pin;
    self->dir = dir;
    self->pull = pull;
    self->intr = intr;
    self->current_output = false;
    self->is_initialized = false;

    self->init = dio_init_impl;
    self->read = dio_read_impl;
    self->write = dio_write_impl;
    self->toggle = dio_toggle_impl;
    self->attach_isr = dio_attach_isr_impl;
}
