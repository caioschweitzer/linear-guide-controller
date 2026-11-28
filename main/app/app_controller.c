#include "app_controller.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "esp_attr.h"
#include "driver/gpio_filter.h"

#define APP_EMERGENCY_DEBOUNCE_TICKS 10 // 10 ms continuous HIGH at 1000 Hz

static const char *app_state_to_str(app_state_t state) {
    switch (state) {
        case APP_STATE_IDLE:           return "IDLE  ";
        case APP_STATE_MOVING:         return "MOVING";
        case APP_STATE_EMERGENCY:      return "EMERG ";
        case APP_STATE_HOMING:         return "HOMING";
        case APP_STATE_OPEN_LOOP_TEST: return "OPNLP ";
        default:                       return "UNK   ";
    }
}

static void app_format_lcd_lines(float pos_mm, float vel_mm_s, app_state_t state, char *line1, char *line2) {
    if (isnan(pos_mm) || isinf(pos_mm)) pos_mm = 0.0f;
    if (isnan(vel_mm_s) || isinf(vel_mm_s)) vel_mm_s = 0.0f;
    snprintf(line1, 17, "P:%7.2f mm    ", pos_mm);
    snprintf(line2, 17, "V:%5.1f S:%-6s", vel_mm_s, app_state_to_str(state));
    line1[16] = '\0';
    line2[16] = '\0';
}

static void IRAM_ATTR app_emergency_isr(void *ctx) {
    app_controller_t *self = (app_controller_t *)ctx;
    if (!self) return;

    // Glitch rejection: verify pin is still active-high; Core 1 performs 10 ms continuous debounce
    if (gpio_get_level((gpio_num_t)APP_PIN_BTN_EMERGENCY) == 0) {
        return;
    }

    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    if (self->control_task_handle != NULL) {
        vTaskNotifyGiveFromISR(self->control_task_handle, &xHigherPriorityTaskWoken);
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
}

static bool app_request_state_impl(app_controller_t *self, app_state_t new_state) {
    if (!self) return false;

    app_state_t current = (app_state_t)atomic_load(&self->state);
    bool emerg_active = self->btn_emergency.is_pressed(&self->btn_emergency);

    if (new_state == APP_STATE_EMERGENCY || emerg_active) {
        atomic_store(&self->state, (uint16_t)APP_STATE_EMERGENCY);
        self->guia.emergency_stop(&self->guia);
        return (new_state == APP_STATE_EMERGENCY);
    }

    // Exiting EMERGENCY requires explicit IDLE reset while button is released
    if (current == APP_STATE_EMERGENCY && new_state != APP_STATE_IDLE) {
        return false;
    }

    atomic_store(&self->state, (uint16_t)new_state);

    switch (new_state) {
        case APP_STATE_IDLE:
            self->guia.stop_idle(&self->guia);
            break;
        case APP_STATE_MOVING:
            self->guia.start_closed_loop(&self->guia);
            break;
        case APP_STATE_HOMING:
            self->guia.start_homing(&self->guia);
            break;
        case APP_STATE_OPEN_LOOP_TEST: {
            float ol_pwm = 100.0f;
            uint16_t ol_mode = GUIA_OPEN_LOOP_MODE_BRAKE;
            float ol_coast_pos = 400.0f;
            if (self->modbus) {
                self->modbus->get_open_loop_config(self->modbus->regs, &ol_pwm, &ol_mode, &ol_coast_pos);
            }
            self->guia.start_open_loop(&self->guia, ol_pwm, ol_mode, ol_coast_pos);
            break;
        }
        default:
            self->guia.stop_idle(&self->guia);
            break;
    }

    return true;
}

static void app_trigger_emergency_impl(app_controller_t *self) {
    if (!self) return;
    atomic_store(&self->state, (uint16_t)APP_STATE_EMERGENCY);
    self->guia.emergency_stop(&self->guia);
    if (self->control_task_handle != NULL) {
        xTaskNotifyGive(self->control_task_handle);
    }
}

// Core 1: Deterministic 1000 Hz Real-Time Control Loop (GuiaLinear boundary)
static void app_control_task_core1(void *pvParameters) {
    app_controller_t *self = (app_controller_t *)pvParameters;
    TickType_t last_wake = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(1); // 1000 Hz (dt = 0.001s)
    uint8_t emerg_high_ticks = 0;

    while (1) {
        (void)ulTaskNotifyTake(pdTRUE, 0);

        // Hardware emergency requires 10 ms continuous HIGH to reject EMI spikes
        if (self->btn_emergency.is_pressed(&self->btn_emergency)) {
            if (emerg_high_ticks < APP_EMERGENCY_DEBOUNCE_TICKS) {
                emerg_high_ticks++;
            }
            if (emerg_high_ticks >= APP_EMERGENCY_DEBOUNCE_TICKS) {
                atomic_store(&self->state, (uint16_t)APP_STATE_EMERGENCY);
                self->guia.emergency_stop(&self->guia);
            }
        } else {
            emerg_high_ticks = 0;
        }

        self->guia.step(&self->guia, 0.001f);

        vTaskDelayUntil(&last_wake, period);
    }
}

// Core 0: Application Supervision Task (Modbus RTU, FSM, Start Button, Display & LED)
static void app_supervision_task_core0(void *pvParameters) {
    app_controller_t *self = (app_controller_t *)pvParameters;

    while (1) {
        uint32_t now_ms = millis();

        // 1. Poll Modbus slave (non-blocking / short wait)
        if (self->modbus && self->modbus->poll) {
            self->modbus->poll(self->modbus->ctx, 2);
        }

        // 2. Hardware emergency is debounced (10 ms) and latched by Core 1 control loop

        // 3. Process physical Start button with 50 ms debounce (toggle IDLE <-> MOVING)
        bool start_raw = self->btn_start.is_pressed(&self->btn_start);
        if (start_raw != self->start_last_raw) {
            self->start_last_change_ms = now_ms;
            self->start_last_raw = start_raw;
        }
        if ((now_ms - self->start_last_change_ms) >= 50 && start_raw != self->start_stable) {
            self->start_stable = start_raw;
            if (self->start_stable) {
                app_state_t cur = (app_state_t)atomic_load(&self->state);
                if (cur == APP_STATE_IDLE) {
                    self->request_state(self, APP_STATE_MOVING);
                } else if (cur == APP_STATE_MOVING) {
                    self->request_state(self, APP_STATE_IDLE);
                }
            }
        }

        // 4. Process Modbus commands and remote coils
        uint16_t cmd = self->modbus ? self->modbus->pop_command(self->modbus->regs) : MB_CMD_NONE;
        if (cmd == MB_CMD_START) {
            self->request_state(self, APP_STATE_MOVING);
        } else if (cmd == MB_CMD_STOP || cmd == MB_CMD_RESET) {
            self->request_state(self, APP_STATE_IDLE);
        } else if (cmd == MB_CMD_HOME) {
            self->request_state(self, APP_STATE_HOMING);
        } else if (cmd == MB_CMD_OPEN_LOOP_TEST) {
            self->request_state(self, APP_STATE_OPEN_LOOP_TEST);
        } else if (cmd == MB_CMD_SINE_START) {
            if (!self->btn_emergency.is_pressed(&self->btn_emergency) &&
                (app_state_t)atomic_load(&self->state) != APP_STATE_EMERGENCY) {
                float center = 250.0f, amp = 100.0f, freq = 0.25f;
                uint16_t cycles = 0;
                self->modbus->get_sine_config(self->modbus->regs, &center, &amp, &freq, &cycles);
                atomic_store(&self->state, (uint16_t)APP_STATE_MOVING);
                self->guia.start_sine(&self->guia, center, amp, freq, cycles);
            }
        } else if (cmd == MB_CMD_SINE_STOP) {
            self->guia.stop_sine(&self->guia);
        } else if (cmd == MB_CMD_SIMULATE_EMERGENCY) {
            self->trigger_emergency(self);
        }

        if (self->modbus && self->modbus->pop_remote_emergency(self->modbus->regs)) {
            self->trigger_emergency(self);
        }
        if (self->modbus && self->modbus->pop_remote_start(self->modbus->regs)) {
            self->request_state(self, APP_STATE_MOVING);
        }

        // 5. Forward setpoint (when native sine generator is inactive) and PID gains from Modbus to GuiaLinear
        guia_telemetry_t pre_tel = self->guia.get_telemetry(&self->guia);
        if (self->modbus) {
            if (!pre_tel.sine_active) {
                float sp = self->modbus->get_setpoint(self->modbus->regs);
                self->guia.set_setpoint(&self->guia, sp);
            } else {
                self->modbus->set_setpoint_readback(self->modbus->regs, pre_tel.setpoint_mm);
            }

            float kp = self->guia.kp;
            float ki = self->guia.ki;
            float kd = self->guia.kd;
            self->modbus->get_pid_gains(self->modbus->regs, &kp, &ki, &kd);
            if (kp != self->guia.kp || ki != self->guia.ki || kd != self->guia.kd) {
                self->guia.set_pid_gains(&self->guia, kp, ki, kd);
            }
        }

        // 6. Read telemetry from GuiaLinear and sync autonomous routine completion (HOMING / OPEN_LOOP)
        guia_telemetry_t tel = self->guia.get_telemetry(&self->guia);
        app_state_t state = (app_state_t)atomic_load(&self->state);
        if ((state == APP_STATE_HOMING || state == APP_STATE_OPEN_LOOP_TEST) && tel.routine_finished) {
            atomic_store(&self->state, (uint16_t)APP_STATE_IDLE);
            state = APP_STATE_IDLE;
        }

        // 7. Update Status LED blink pattern according to FSM state
        uint32_t blink_ms = 0;
        switch (state) {
            case APP_STATE_IDLE:           blink_ms = 0;   break; // Solid ON
            case APP_STATE_MOVING:         blink_ms = 500; break; // 1 Hz
            case APP_STATE_EMERGENCY:      blink_ms = 100; break; // 5 Hz
            case APP_STATE_HOMING:         blink_ms = 250; break; // 2 Hz
            case APP_STATE_OPEN_LOOP_TEST: blink_ms = 125; break; // 4 Hz
            default:                       blink_ms = 0;   break;
        }
        self->led.update_blink(&self->led, blink_ms, now_ms);

        // 8. Publish telemetry & indexed burst buffer sample to ModbusSlave
        uint8_t discrete_bits = 0;
        if (self->btn_emergency.is_pressed(&self->btn_emergency))     discrete_bits |= (1U << 0);
        if (self->btn_start.is_pressed(&self->btn_start))             discrete_bits |= (1U << 1);
        if (self->btn_safety_enable.is_pressed(&self->btn_safety_enable)) discrete_bits |= (1U << 2);
        if (tel.is_home_pressed)                                      discrete_bits |= (1U << 3);

        if (self->modbus) {
            self->modbus->set_telemetry(self->modbus->regs, tel.position_mm, tel.velocity_mm_s,
                                        tel.effort_pct, (uint16_t)state, discrete_bits, self->led.state);

            uint16_t b_idx = self->modbus->get_burst_read_index(self->modbus->regs);
            uint16_t b_status = 0;
            uint16_t b_count = 0;
            guia_burst_sample_t b_sample = {0};
            self->guia.get_burst_sample(&self->guia, b_idx, &b_status, &b_count, &b_sample);
            self->modbus->set_burst_sample(self->modbus->regs, b_status, b_count,
                                           b_sample.time_ms, b_sample.position_mm,
                                           b_sample.velocity_mm_s, b_sample.duty_pct);
        }

        // 9. Refresh 16x2 I2C LCD Display at 2 Hz (every 500 ms)
        if ((now_ms - self->last_lcd_refresh_ms) >= 500) {
            char line1[17];
            char line2[17];
            app_format_lcd_lines(tel.position_mm, tel.velocity_mm_s, state, line1, line2);
            self->display.write_lines(&self->display, line1, line2, now_ms);
            self->last_lcd_refresh_ms = now_ms;
        }
    }
}

static esp_err_t app_controller_init_impl(app_controller_t *self) {
    if (!self) return ESP_ERR_INVALID_ARG;

    self->btn_start.init(&self->btn_start);
    self->btn_emergency.init(&self->btn_emergency);
    self->btn_safety_enable.init(&self->btn_safety_enable);
    self->led.init(&self->led);
    self->display.init(&self->display);
    self->guia.init(&self->guia);
    if (self->modbus && self->modbus->init) {
        self->modbus->init(self->modbus->ctx);
    }

    self->btn_emergency.attach_isr(&self->btn_emergency, app_emergency_isr, self);

    gpio_pin_glitch_filter_config_t emerg_filter_cfg = {
        .clk_src = GLITCH_FILTER_CLK_SRC_DEFAULT,
        .gpio_num = (gpio_num_t)APP_PIN_BTN_EMERGENCY,
    };
    gpio_glitch_filter_handle_t emerg_filter = NULL;
    if (gpio_new_pin_glitch_filter(&emerg_filter_cfg, &emerg_filter) == ESP_OK) {
        gpio_glitch_filter_enable(emerg_filter);
    }

    return ESP_OK;
}

static void app_controller_start_impl(app_controller_t *self) {
    if (!self) return;

    // Core 1: 1000 Hz Real-Time Control Task for GuiaLinear
    xTaskCreatePinnedToCore(
        app_control_task_core1,
        "GuiaControl100Hz",
        4096,
        self,
        10,
        &self->control_task_handle,
        1
    );

    // Core 0: Application Supervision, Modbus RTU & IHM Task
    xTaskCreatePinnedToCore(
        app_supervision_task_core0,
        "AppSupervision",
        4096,
        self,
        5,
        &self->supervision_task_handle,
        0
    );
}

void app_controller_create(app_controller_t *self, modbus_if_t *modbus) {
    if (!self) return;
    memset(self, 0, sizeof(*self));

    self->modbus = modbus;

    // Level 3 Machine: GuiaLinear
    guia_linear_create(
        &self->guia,
        APP_PIN_MOTOR_PWM, APP_PIN_MOTOR_IN1, APP_PIN_MOTOR_IN2, APP_MOTOR_PWM_FREQ_HZ,
        APP_PIN_ENCODER_A, APP_PIN_ENCODER_B, APP_ENCODER_GLITCH_NS,
        APP_PIN_HOME_SENSOR
    );

    // Level 2 Drivers: Panel Buttons, LED, Display, ModbusSlave
    botao_create(&self->btn_start, APP_PIN_BTN_START, true, DIO_PULL_DOWN, DIO_INTR_NONE);
    botao_create(&self->btn_emergency, APP_PIN_BTN_EMERGENCY, true, DIO_PULL_DOWN, DIO_INTR_RISING);
    botao_create(&self->btn_safety_enable, APP_PIN_SAFETY_ENABLE, true, DIO_PULL_DOWN, DIO_INTR_NONE);
    led_create(&self->led, APP_PIN_LED_STATUS);
    display_create(&self->display, APP_PIN_I2C_SDA, APP_PIN_I2C_SCL, APP_LCD_I2C_ADDR, APP_LCD_I2C_FREQ_HZ);

    atomic_init(&self->state, (uint16_t)APP_STATE_IDLE);

    self->init = app_controller_init_impl;
    self->start = app_controller_start_impl;
    self->request_state = app_request_state_impl;
    self->trigger_emergency = app_trigger_emergency_impl;
}
