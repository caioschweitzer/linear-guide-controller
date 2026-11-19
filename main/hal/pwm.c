#include "pwm.h"
#include <math.h>

static esp_err_t pwm_init_impl(pwm_t *self) {
    if (!self || self->freq_hz == 0) return ESP_ERR_INVALID_ARG;

    self->period_ticks = PWM_RESOLUTION_HZ / self->freq_hz;

    mcpwm_timer_config_t timer_conf = {
        .group_id = 0,
        .clk_src = MCPWM_TIMER_CLK_SRC_DEFAULT,
        .resolution_hz = PWM_RESOLUTION_HZ,
        .period_ticks = self->period_ticks,
        .count_mode = MCPWM_TIMER_COUNT_MODE_UP,
    };
    esp_err_t ret = mcpwm_new_timer(&timer_conf, &self->timer);
    if (ret != ESP_OK) return ret;

    mcpwm_operator_config_t oper_conf = {
        .group_id = 0,
    };
    ret = mcpwm_new_operator(&oper_conf, &self->oper);
    if (ret != ESP_OK) return ret;

    ret = mcpwm_operator_connect_timer(self->oper, self->timer);
    if (ret != ESP_OK) return ret;

    mcpwm_comparator_config_t cmpr_conf = {
        .flags = {
            .update_cmp_on_tez = true,
        },
    };
    ret = mcpwm_new_comparator(self->oper, &cmpr_conf, &self->cmpr);
    if (ret != ESP_OK) return ret;

    mcpwm_comparator_set_compare_value(self->cmpr, 0);

    mcpwm_generator_config_t gen_conf = {
        .gen_gpio_num = self->pin,
    };
    ret = mcpwm_new_generator(self->oper, &gen_conf, &self->gen);
    if (ret != ESP_OK) return ret;

    mcpwm_generator_set_action_on_timer_event(
        self->gen,
        MCPWM_GEN_TIMER_EVENT_ACTION(MCPWM_TIMER_DIRECTION_UP, MCPWM_TIMER_EVENT_EMPTY, MCPWM_GEN_ACTION_HIGH)
    );
    mcpwm_generator_set_action_on_compare_event(
        self->gen,
        MCPWM_GEN_COMPARE_EVENT_ACTION(MCPWM_TIMER_DIRECTION_UP, self->cmpr, MCPWM_GEN_ACTION_LOW)
    );

    ret = mcpwm_timer_enable(self->timer);
    if (ret != ESP_OK) return ret;

    ret = mcpwm_timer_start_stop(self->timer, MCPWM_TIMER_START_NO_STOP);
    if (ret != ESP_OK) return ret;

    self->current_duty_pct = 0.0f;
    self->is_initialized = true;
    return ESP_OK;
}

static esp_err_t pwm_set_duty_impl(pwm_t *self, float duty_pct) {
    if (!self || !self->is_initialized) return ESP_ERR_INVALID_STATE;

    if (isnan(duty_pct) || isinf(duty_pct) || duty_pct < 0.0f) {
        duty_pct = 0.0f;
    } else if (duty_pct > 100.0f) {
        duty_pct = 100.0f;
    }

    uint32_t cmp_val = (uint32_t)((duty_pct / 100.0f) * (float)self->period_ticks);
    esp_err_t ret = mcpwm_comparator_set_compare_value(self->cmpr, cmp_val);
    if (ret == ESP_OK) {
        self->current_duty_pct = duty_pct;
    }
    return ret;
}

void pwm_create(pwm_t *self, int pin, uint32_t freq_hz) {
    if (!self) return;
    self->pin = pin;
    self->freq_hz = freq_hz;
    self->period_ticks = 0;
    self->current_duty_pct = 0.0f;
    self->is_initialized = false;
    self->timer = NULL;
    self->oper = NULL;
    self->cmpr = NULL;
    self->gen = NULL;

    self->init = pwm_init_impl;
    self->set_duty = pwm_set_duty_impl;
}
