#ifndef APP_CONTROLLER_H
#define APP_CONTROLLER_H

#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "timer.h"
#include "botao.h"
#include "led.h"
#include "display.h"
#include "modbus_if.h"
#include "guia_linear.h"

#ifdef __cplusplus
extern "C" {
#endif

// Hardware Pinout (ESP32-S3)
#define APP_PIN_MOTOR_PWM       4
#define APP_PIN_MOTOR_IN1       5
#define APP_PIN_MOTOR_IN2       6
#define APP_PIN_ENCODER_A       14
#define APP_PIN_ENCODER_B       15
#define APP_PIN_HOME_SENSOR     37
#define APP_PIN_BTN_START       11
#define APP_PIN_BTN_EMERGENCY   12
#define APP_PIN_SAFETY_ENABLE   13
#define APP_PIN_I2C_SDA         1
#define APP_PIN_I2C_SCL         2
#define APP_PIN_LED_STATUS      7
#define APP_PIN_ETH_SCLK        18
#define APP_PIN_ETH_MOSI        8
#define APP_PIN_ETH_MISO        10
#define APP_PIN_ETH_CS          21
#define APP_PIN_ETH_RST         9
#define APP_PIN_ETH_INT         17
#define APP_ETH_SPI_CLOCK_MHZ   5

#define APP_MOTOR_PWM_FREQ_HZ   20000
#define APP_ENCODER_GLITCH_NS   1000
#define APP_LCD_I2C_ADDR        0x27
#define APP_LCD_I2C_FREQ_HZ     50000

typedef enum {
    APP_STATE_IDLE = 0,
    APP_STATE_MOVING = 1,
    APP_STATE_EMERGENCY = 2,
    APP_STATE_HOMING = 3,
    APP_STATE_OPEN_LOOP_TEST = 4
} app_state_t;

typedef struct app_controller_s {
    // Subsystems (modbus injected via Dependency Injection)
    guia_linear_t guia;
    modbus_if_t *modbus;
    display_t display;
    led_t led;
    botao_t btn_start;
    botao_t btn_emergency;
    botao_t btn_safety_enable;

    // System FSM state (atomic for ISR preemption safety)
    _Atomic uint16_t state;

    // Start button software debounce state
    bool start_last_raw;
    bool start_stable;
    uint32_t start_last_change_ms;

    // Display pacing
    uint32_t last_lcd_refresh_ms;

    // FreeRTOS Task handles
    TaskHandle_t control_task_handle;
    TaskHandle_t supervision_task_handle;

    // Object methods (Padrão A)
    esp_err_t (*init)(struct app_controller_s *self);
    void (*start)(struct app_controller_s *self);
    bool (*request_state)(struct app_controller_s *self, app_state_t new_state);
    void (*trigger_emergency)(struct app_controller_s *self);
} app_controller_t;

void app_controller_create(app_controller_t *self, modbus_if_t *modbus);

#ifdef __cplusplus
}
#endif

#endif // APP_CONTROLLER_H
