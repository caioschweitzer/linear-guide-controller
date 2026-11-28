#include "pcnt.h"
#include "esp_attr.h"

static bool IRAM_ATTR pcnt_on_reach_isr(pcnt_unit_handle_t unit, const pcnt_watch_event_data_t *edata, void *user_ctx) {
    pcnt_t *self = (pcnt_t *)user_ctx;
    if (!self) return false;

    portENTER_CRITICAL_ISR(&self->spinlock);
    if (edata->watch_point_value == PCNT_WATCHPOINT_MAX) {
        self->accumulated_overflows++;
        pcnt_unit_clear_count(unit);
    } else if (edata->watch_point_value == PCNT_WATCHPOINT_MIN) {
        self->accumulated_overflows--;
        pcnt_unit_clear_count(unit);
    }
    portEXIT_CRITICAL_ISR(&self->spinlock);

    return false;
}

static esp_err_t pcnt_init_impl(pcnt_t *self) {
    if (!self) return ESP_ERR_INVALID_ARG;

    gpio_pullup_en((gpio_num_t)self->gpio_a);
    gpio_pullup_en((gpio_num_t)self->gpio_b);

    pcnt_unit_config_t unit_config = {
        .low_limit = -32768,
        .high_limit = 32767,
    };
    esp_err_t ret = pcnt_new_unit(&unit_config, &self->unit);
    if (ret != ESP_OK) return ret;

    pcnt_glitch_filter_config_t filter_config = {
        .max_glitch_ns = self->max_glitch_ns,
    };
    ret = pcnt_unit_set_glitch_filter(self->unit, &filter_config);
    if (ret != ESP_OK) return ret;

    pcnt_chan_config_t chan_a_config = {
        .edge_gpio_num = self->gpio_a,
        .level_gpio_num = self->gpio_b,
    };
    ret = pcnt_new_channel(self->unit, &chan_a_config, &self->chan_a);
    if (ret != ESP_OK) return ret;

    pcnt_chan_config_t chan_b_config = {
        .edge_gpio_num = self->gpio_b,
        .level_gpio_num = self->gpio_a,
    };
    ret = pcnt_new_channel(self->unit, &chan_b_config, &self->chan_b);
    if (ret != ESP_OK) return ret;

    pcnt_channel_set_edge_action(self->chan_a, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_DECREASE);
    pcnt_channel_set_level_action(self->chan_a, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE);

    pcnt_channel_set_edge_action(self->chan_b, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_DECREASE);
    pcnt_channel_set_level_action(self->chan_b, PCNT_CHANNEL_LEVEL_ACTION_INVERSE, PCNT_CHANNEL_LEVEL_ACTION_KEEP);

    pcnt_unit_add_watch_point(self->unit, PCNT_WATCHPOINT_MAX);
    pcnt_unit_add_watch_point(self->unit, PCNT_WATCHPOINT_MIN);

    pcnt_event_callbacks_t cbs = {
        .on_reach = pcnt_on_reach_isr,
    };
    ret = pcnt_unit_register_event_callbacks(self->unit, &cbs, self);
    if (ret != ESP_OK) return ret;

    self->spinlock = (portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;
    self->accumulated_overflows = 0;

    ret = pcnt_unit_enable(self->unit);
    if (ret != ESP_OK) return ret;

    ret = pcnt_unit_clear_count(self->unit);
    if (ret != ESP_OK) return ret;

    ret = pcnt_unit_start(self->unit);
    if (ret != ESP_OK) return ret;

    self->is_initialized = true;
    return ESP_OK;
}

static int32_t pcnt_get_count_impl(pcnt_t *self) {
    if (!self || !self->is_initialized) return 0;

    int hw_count = 0;
    if (pcnt_unit_get_count(self->unit, &hw_count) != ESP_OK) {
        return 0;
    }

    portENTER_CRITICAL(&self->spinlock);
    int32_t overflow = self->accumulated_overflows;
    portEXIT_CRITICAL(&self->spinlock);

    return (overflow * PCNT_WATCHPOINT_MAX) + (int32_t)hw_count;
}

static esp_err_t pcnt_clear_impl(pcnt_t *self) {
    if (!self || !self->is_initialized) return ESP_ERR_INVALID_STATE;

    portENTER_CRITICAL(&self->spinlock);
    self->accumulated_overflows = 0;
    esp_err_t ret = pcnt_unit_clear_count(self->unit);
    portEXIT_CRITICAL(&self->spinlock);

    return ret;
}

void pcnt_create(pcnt_t *self, int gpio_a, int gpio_b, uint32_t max_glitch_ns) {
    if (!self) return;
    self->gpio_a = gpio_a;
    self->gpio_b = gpio_b;
    self->max_glitch_ns = max_glitch_ns;
    self->accumulated_overflows = 0;
    self->is_initialized = false;
    self->unit = NULL;
    self->chan_a = NULL;
    self->chan_b = NULL;

    self->init = pcnt_init_impl;
    self->get_count = pcnt_get_count_impl;
    self->clear = pcnt_clear_impl;
}
