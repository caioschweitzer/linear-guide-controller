# Chapter 2: Hardware Electronics & Electrical Wiring

## 1. System Pinout Specification (ESP32-S3)

All pin assignments are centralized in `main/app/app_controller.h` and passed down through the object constructors into the Drivers and HAL layers:

| Peripheral / Signal | ESP32-S3 GPIO | HAL / Driver Module | Electrical Characteristics |
| :--- | :--- | :--- | :--- |
| **I2C Display SDA** | `GPIO 1` | `hal/i2c` → `drivers/display` | Open-Drain I2C Data (`50 kHz`, Internal Pull-Up) |
| **I2C Display SCL** | `GPIO 2` | `hal/i2c` → `drivers/display` | Open-Drain I2C Clock (`50 kHz`, Internal Pull-Up) |
| **Motor PWM Enable** | `GPIO 4` | `hal/pwm` → `drivers/motor` | 20 kHz MCPWM Output (`0.0%` to `100.0%` duty) |
| **Motor Direction IN1** | `GPIO 5` | `hal/dio` → `drivers/motor` | Digital Output (H-Bridge Direction 1) |
| **Motor Direction IN2** | `GPIO 6` | `hal/dio` → `drivers/motor` | Digital Output (H-Bridge Direction 2) |
| **Status LED Indicator** | `GPIO 7` | `hal/dio` → `drivers/led` | Digital Output Active-HIGH (Internal Pull-Down) |
| **Start Button** | `GPIO 11` | `hal/dio` → `drivers/botao` | Active-HIGH Input (Internal Pull-Down, 50 ms debounce, toggles `IDLE ↔ MOVING`) |
| **Emergency Stop Button** | `GPIO 12` | `hal/dio` → `drivers/botao` | Active-HIGH Input (Internal Pull-Down, Rising-Edge IRAM ISR) |
| **Safety Enable Input** | `GPIO 13` | `hal/dio` → `drivers/botao` | Active-HIGH Input (Internal Pull-Down, reported in Modbus Discrete Bit 2) |
| **Encoder Phase A** | `GPIO 14` | `hal/pcnt` → `drivers/encoder` | X4 Quadrature Input (Internal Pull-Up, 1000 ns glitch filter) |
| **Encoder Phase B** | `GPIO 15` | `hal/pcnt` → `drivers/encoder` | X4 Quadrature Input (Internal Pull-Up, 1000 ns glitch filter) |
| **USB Serial JTAG D- / D+** | `GPIO 19` / `GPIO 20` | `hal/usart` → `drivers/modbus` | Native USB-C Modbus RTU (`115200 8N1`, Slave ID `1`) |
| **Home Sensor** | `GPIO 37` | `hal/dio` → `drivers/botao` | Active-HIGH when triggered (NC/NF sensor wired to GND, Internal Pull-Up) |

---

## 2. Emergency Stop & Safety Interlock

```text
                  +3.3V Power Rail
                           │
                    ┌──────┴──────┐
                    │ Push-Button │  (Normally Open / Active-HIGH)
                    │  (E-Stop)   │
                    └──────┬──────┘
                           │
   ESP32-S3 GPIO 12 ◄──────┴───────┐
   (Rising-Edge ISR)               │
                             ┌─────┴─────┐
                             │ Internal  │
                             │ Pull-Down │
                             └─────┬─────┘
                                  GND
```

### Safety Interlock Behavior
1. When `GPIO 12` rises `HIGH`, `app_emergency_isr()` (IRAM-resident) validates the pin level for glitch rejection, atomically sets `state = APP_STATE_EMERGENCY`, and immediately wakes the Core 1 `GuiaControl100Hz` task via `vTaskNotifyGiveFromISR`.
2. The Core 1 task commands `guia.emergency_stop(&guia)` and `servo.brake(&servo)` (`IN1=0, IN2=0, PWM=0%`).
3. Leaving `APP_STATE_EMERGENCY` requires releasing the physical E-Stop button (`GPIO 12 == LOW`) and sending an explicit `MB_CMD_RESET` or `MB_CMD_STOP` command.

---

## 3. Home Sensor Circuitry (NC / NF to GND)

```text
       +3.3V (Internal Pull-Up ~45kΩ)
             │
             ├──────────────────────────► ESP32-S3 GPIO 37 (Digital Input)
             │
        ┌────┴────┐
        │ SENSOR  │ (NC / NF Sensor — Closed to GND when away from Home)
        └────┬────┘
             │
            GND
```

- **Away from Home**: NC contact closed to GND → `GPIO 37 == LOW` → `sensor_home.is_pressed() == false`.
- **At Home (or Broken Wire Fail-Safe)**: NC contact opens → pull-up drives `GPIO 37 == HIGH` → `sensor_home.is_pressed() == true`. `guia_linear_t` immediately brakes, zeroes the encoder, resets kinematics blocks, and signals routine completion.

---

## 4. Motor Driver & H-Bridge Interface

Driven by `drivers/motor.c` via `hal/pwm.c` (MCPWM 20 kHz) and two `hal/dio.c` pins (`IN1`, `IN2`):
- **Forward (`effort > 0`)**: `IN1 = 1`, `IN2 = 0`, `PWM = |effort|%`.
- **Reverse (`effort < 0`)**: `IN1 = 0`, `IN2 = 1`, `PWM = |effort|%`.
- **Brake (`brake()` or `effort == 0`)**: `IN1 = 0`, `IN2 = 0`, `PWM = 0%`.
- **Direction Reversal Protection**: Automatically inserts a `100 µs` passive short-brake (`delay_us(100)`) when reversing polarity to prevent shoot-through and reduce back-EMF stress.

---

## 5. User Interface (IHM) & Native USB Interface

- **HD44780 16x2 I2C LCD**: Address `0x27`, `50 kHz` on `GPIO 1` (SDA) / `GPIO 2` (SCL), driven in 4-bit PCF8574 mode with non-blocking automatic reconnection (`2000 ms` retry cooldown) upon I2C NACK.
- **Native USB Serial JTAG (`GPIO 19` / `GPIO 20`)**: Carries binary Modbus RTU frames at `115200 8N1`. `hal/usart.c` suppresses ESP-IDF ASCII logs (`esp_log_level_set("*", ESP_LOG_NONE)`) to keep the binary stream uncorrupted.
