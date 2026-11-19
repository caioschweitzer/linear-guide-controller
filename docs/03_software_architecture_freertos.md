# Chapter 3: 4-Layer OO-C Architecture & FreeRTOS Concurrency

## 1. Object-Oriented C Architecture (4 Abstraction Layers + Control Blocks)

The firmware is structured into **4 strict abstraction layers** plus a dedicated **Control Block Functions** module. Every hardware, driver, machine, and application object follows **Padrão A** (C `struct` containing both instance state and direct function pointers as methods, initialized by a `*_create()` constructor):

```text
┌─────────────────────────────────────────────────────────────────────────────┐
│ LEVEL 4: APLICAÇÃO (main/app/)                                              │
│   app_controller_t (main.c, app_controller.h/.c)                            │
│   • Owns the FreeRTOS Concurrency Boundary (Core 0 & Core 1 Tasks)          │
│   • Manages System FSM (IDLE, MOVING, HOMING, OPEN_LOOP_TEST, EMERGENCY)    │
│   • Polls modbus_t, reads panel buttons, updates display_t & led_t          │
│   • Sends setpoints, PID gains, and mode commands to guia_linear_t          │
└──────────────────┬──────────────────────────────────────┬───────────────────┘
                   │                                      │
   ══════ FREERTOS CONCURRENCY BOUNDARY (Core 0 ↔ Core 1) ══════
                   │                                      │
┌──────────────────▼─────────────────────────┐            │
│ LEVEL 3: MÁQUINA (main/maquina/)           │            │
│   guia_linear_t                            │            │
│   • Composes servo_motor_t + botao_t (Home)│            │
│   • Executes wire-by-wire Control Blocks   │            │
│     (main/blocos/control_blocks.h/.c)      │            │
│   • Autonomous Homing & Open-Loop Essay    │            │
│   • Captures 825-sample Burst Buffer       │            │
│   └─► servo_motor_t (Raw/Angular)          │            │
│       • Composes motor_t + encoder_t       │            │
└──────────────┬────────────────┬────────────┘            │
               │                │                         │
┌──────────────▼────────────────▼─────────────────────────▼───────────────────┐
│ LEVEL 2: DRIVERS (main/drivers/)                                            │
│   motor_t   encoder_t   botao_t   led_t   display_t   modbus_t              │
│   (Pure device/protocol drivers operating strictly via Level 1 HAL)         │
└──────┬──────────┬──────────┬────────┬─────────┬────────────┬────────────────┘
       │          │          │        │         │            │
┌──────▼──────────▼──────────▼────────▼─────────▼────────────▼────────────────┐
│ LEVEL 1: HAL (main/hal/) — Pure ESP-IDF v6.0 (ESP32-S3)                     │
│   pwm_t   pcnt_t   dio_t   i2c_t   usart_t   timer (millis/micros/delay_us) │
└─────────────────────────────────────────────────────────────────────────────┘
```

### Directory Layout (`main/`)

| Layer | Directory | Files | Responsibility |
| :--- | :--- | :--- | :--- |
| **Level 1: HAL** | `main/hal/` | `dio.h/.c`, `pwm.h/.c`, `pcnt.h/.c`, `timer.h/.c`, `i2c.h/.c`, `usart.h/.c` | Encapsulates ESP-IDF peripherals (`GPIO`, `MCPWM`, `PCNT`, `esp_timer`, `I2C Master`, `USB-Serial-JTAG`). `timer.h` provides global `millis()`, `micros()`, `delay_us()`. |
| **Level 2: Drivers** | `main/drivers/` | `motor.h/.c`, `encoder.h/.c`, `botao.h/.c`, `led.h/.c`, `display.h/.c`, `modbus.h/.c` | Hardware devices and pure Modbus RTU protocol driver using only Level 1 HAL. |
| **Control Blocks** | `main/blocos/` | `control_blocks.h/.c` | Pure/stateful block functions (`blk_sum`, `blk_sum3`, `blk_gain`, `blk_clamp`, `blk_deadband`, `blk_saturation`, `blk_integrator_aw`, `blk_derivative`, `blk_lowpass_ema`). |
| **Level 3: Máquina** | `main/maquina/` | `servo_motor.h/.c`, `guia_linear.h/.c` | Physical mechatronic machines: raw `servo_motor_t` and autonomous `guia_linear_t` (frequency-agnostic `step(self, dt)`). |
| **Level 4: Aplicação** | `main/app/` | `app_controller.h/.c`, `main.c` | Dual-core FreeRTOS orchestration, FSM, Modbus↔GuiaLinear glue, panel buttons, and IHM updates. |

---

## 2. Dual-Core FreeRTOS Concurrency Boundary

FreeRTOS concurrency is isolated strictly at the boundary between **Aplicação** (`Core 0`) and **GuiaLinear** (`Core 1`):

```text
                       ESP32-S3 DUAL-CORE PROCESSOR
 ┌───────────────────────────────────┐   ┌───────────────────────────────────┐
 │              CORE 0               │   │              CORE 1               │
 │    AppSupervision (P5, 4096B)     │   │   GuiaControl100Hz (P10, 4096B)   │
 ├───────────────────────────────────┤   ├───────────────────────────────────┤
 │ • modbus.poll(&modbus, 10 ms)     │   │ • 100 Hz (10 ms) vTaskDelayUntil  │
 │ • Start Button 50 ms debounce     │   │ • Emergency ISR notification check│
 │ • System FSM transitions          │   │ • guia.step(&guia, 0.01f)         │
 │ • Setpoint & PID gain forwarding  │   │   - Control Block Diagram (PID)   │
 │ • Status LED blink update         │   │   - Autonomous Homing             │
 │ • I2C LCD refresh (2 Hz / 500 ms) │   │   - Autonomous Open-Loop + Burst  │
 └─────────────────┬─────────────────┘   └─────────────────▲─────────────────┘
                   │  Thread-Safe Methods (portMUX lock)   │
                   └──────────────► guia_linear_t ─────────┘
                                                           ▲ Direct Notification
                                                ┌──────────┴───────────────┐
                                                │ app_emergency_isr (IRAM) │
                                                │ GPIO 12 Rising Edge      │
                                                └──────────────────────────┘
```

### Synchronization Primitives
- **Atomic FSM State**: `app_controller_t::state` is a C11 `_Atomic uint16_t`, allowing `app_emergency_isr` to preempt to `APP_STATE_EMERGENCY` in $O(1)$ without acquiring a mutex.
- **Boundary Spinlock (`guia_linear_t::lock`)**: A lightweight `portMUX_TYPE` spinlock guards command inputs, telemetry snapshots (`get_telemetry()`), and indexed burst buffer reads (`get_burst_sample()`) across Core 0 and Core 1.

---

## 3. Finite State Machine (FSM)

Managed by `app_controller_t`:

```text
             ┌───────────────┐                        ┌────────────────────┐
             │ APP_STATE_    │                        │ APP_STATE_         │
             │    HOMING     │                        │ OPEN_LOOP_TEST     │
             └───────▲───────┘                        └─────────▲──────────┘
                     │ MB_CMD_HOME (4)                          │ MB_CMD_OPEN_LOOP_TEST (5)
                     │ (auto-returns on routine_finished)       │ (auto-returns on routine_finished)
             ┌───────┴───────┐   Start Button Toggle /          │
             │ APP_STATE_    │◄──────────────────────►┌─────────┴────────┐
             │     IDLE      │   MB_CMD_START / STOP  │ APP_STATE_       │
             └───────▲───────┘                        │     MOVING       │
                     │                                └─────────┬────────┘
                     │ Level-Checked RESET (E-Stop Released)    │
                     │                                          │ GPIO 12 HIGH /
             ┌───────┴───────┐                                  │ MB_CMD_SIMULATE_EMERGENCY (99)
             │ APP_STATE_    │◄─────────────────────────────────┘
             │   EMERGENCY   │ (Lockout: Motor Braked, Requires E-Stop LOW + Reset)
             └───────────────┘
```

### Autonomous Machine Routines in `guia_linear_t`
1. **Homing (`start_homing`)**: Drives `servo` at `-60.0%` until `sensor_home.is_pressed()`, then brakes, zeroes the encoder, resets kinematics blocks, and flags `routine_finished = true`.
2. **Open-Loop Essay (`start_open_loop`)**: Captures up to `825` samples (`{time_ms, position_mm, velocity_mm_s, duty_pct}`) directly into `guia.burst_buffer` at each `step(self, dt)`:
   - **Active Brake (`mode = 0`)**: Drives at `ol_pwm_pct` (`1.0%–100.0%`) until `536.0 mm` (80% travel) or `7500 ms` timeout, then brakes.
   - **Coast-to-Stop (`mode = 1`)**: Drives at `ol_pwm_pct` until `ol_coast_pos_mm` (`50.0–536.0 mm`), drops effort to `0.0%`, and records until natural stop (`|vel| <= 2.0 mm/s` accumulated for `0.15 s` via `dt`), endstop guard (`650.0 mm`), buffer full, or `7500 ms` timeout.
3. **Status LED Patterns**: `IDLE` = solid ON; `MOVING` = 1 Hz (`500 ms`); `HOMING` = 2 Hz (`250 ms`); `OPEN_LOOP_TEST` = 4 Hz (`125 ms`); `EMERGENCY` = 5 Hz (`100 ms`).
