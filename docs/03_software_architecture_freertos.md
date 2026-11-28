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
 │   motor_t  encoder_t  botao_t  led_t  display_t  wiz_eth_t                  │
 │   modbus_if_t ◄── modbus_rtu_t (usart_t) | modbus_tcp_t (netif + esp-modbus)│
 └──────┬──────────┬──────────┬────────┬─────────┬────────────┬────────────────┘
        │          │          │        │         │            │
 ┌──────▼──────────▼──────────▼────────▼─────────▼────────────▼────────────────┐
 │ LEVEL 1: HAL (main/hal/) — Pure ESP-IDF v6.0 (ESP32-S3)                     │
 │   pwm_t  pcnt_t  dio_t  i2c_t  usart_t  spi_t  timer (millis/micros/delay)  │
 └─────────────────────────────────────────────────────────────────────────────┘
```

### Class & Struct Composition Relationships (Padrão A)

Every object embeds its owned lower-level structs by value (zero heap allocation) and exposes methods as function pointers initialized in `*_create()`:

```text
app_controller_t (Nível 4)
 ├── guia: guia_linear_t (Nível 3)
 │    ├── servo: servo_motor_t (Nível 3)
 │    │    ├── motor: motor_t (Nível 2) ──► pwm: pwm_t, in1: dio_t, in2: dio_t (Nível 1)
 │    │    └── encoder: encoder_t (Nível 2) ──► pcnt: pcnt_t (Nível 1)
 │    ├── sensor_home: botao_t (Nível 2) ──► dio: dio_t (Nível 1)
 │    └── blocks: blk_derivative_t, blk_ema_t, blk_integrator_t (main/blocos/)
 ├── modbus: modbus_if_t* (Nível 2 — Injected via Kconfig: modbus_rtu_t | modbus_tcp_t)
 │    ├── modbus_rtu_t ──► usart: usart_t (Nível 1) + mb_reg_bank_t
 │    └── modbus_tcp_t ──► esp_netif_t* (from wiz_eth_t: spi_t + dio_t) + mb_reg_bank_t
 ├── display: display_t (Nível 2) ──► i2c: i2c_t (Nível 1)
 ├── led: led_t (Nível 2) ──► dio: dio_t (Nível 1)
 └── btn_start, btn_emergency, btn_safety_enable: botao_t (Nível 2) ──► dio: dio_t (Nível 1)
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

## 2. Dual-Core FreeRTOS Concurrency & Scheduling Model

The ESP32-S3 runs FreeRTOS configured at **`CONFIG_FREERTOS_HZ = 1000`** (`1 ms` tick resolution), enabling deterministic `1 ms` scheduling via `vTaskDelayUntil`. Concurrency is isolated strictly at the boundary between **Aplicação** (`Core 0`) and **GuiaLinear** (`Core 1`):

```text
                       ESP32-S3 DUAL-CORE PROCESSOR (1 ms RTOS Tick)
 ┌───────────────────────────────────┐   ┌───────────────────────────────────┐
 │              CORE 0               │   │              CORE 1               │
 │    AppSupervision (P5, 4096B)     │   │  app_control_task_core1 (P10, 4KB)│
 ├───────────────────────────────────┤   ├───────────────────────────────────┤
 │ • modbus.poll(&modbus, 2 ms)      │   │ • 1000 Hz (1 ms) vTaskDelayUntil  │
 │ • Start Button 50 ms debounce     │   │ • 10 ms continuous E-Stop debounce│
 │ • System FSM transitions          │   │   (woken by ISR w/ HW glitch filt)│
 │ • Setpoint / Sine / PID forwarding│   │ • guia.step(&guia, 0.001f)        │
 │ • Status LED blink update         │   │   - Control Block Diagram (PID)   │
 │ • I2C LCD refresh (2 Hz / 500 ms) │   │   - Native 1000 Hz Sine Generator │
 └─────────────────┬─────────────────┘   │   - Autonomous Homing & Open-Loop │
                   │                     └─────────────────▲─────────────────┘
                   │  Thread-Safe Methods (portMUX lock)   │
                   └──────────────► guia_linear_t ─────────┘
                                                           ▲ Direct Notification
                                                ┌──────────┴───────────────┐
                                                │ app_emergency_isr (IRAM) │
                                                │ GPIO 12 + Glitch Filter  │
                                                └──────────────────────────┘
```

### FreeRTOS Synchronization & Real-Time Guarantees
- **Task Pinning & Preemption**: `app_control_task_core1` runs pinned to **Core 1** at Priority `10` (highest user priority), completely isolated from USB/Modbus and I2C LCD I/O on **Core 0** (Priority `5`).
- **Deterministic Periodic Execution**: Uses `vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(1))` (with `CONFIG_FREERTOS_HZ=1000`) to maintain a fixed `1 ms` (`1000 Hz`) sample period without cumulative drift.
- **ISR-to-Task Deferred Processing**: `app_emergency_isr` (IRAM-resident) + ESP32-S3 hardware pin glitch filter (`gpio_new_pin_glitch_filter`) wakes Core 1 immediately via `vTaskNotifyGiveFromISR` / `portYIELD_FROM_ISR`. Core 1 requires `10 ms` continuous `HIGH` (`APP_EMERGENCY_DEBOUNCE_TICKS = 10`) before latching `APP_STATE_EMERGENCY`, rejecting EMI spikes from motor PWM switching.
- **Atomic FSM State**: `app_controller_t::state` is a C11 `_Atomic uint16_t`, allowing lock-free state queries and emergency transitions across ISRs and both cores.
- **Boundary Spinlock (`guia_linear_t::lock`)**: A lightweight `portMUX_TYPE` spinlock (`portENTER_CRITICAL` / `portEXIT_CRITICAL`) guards command inputs, sine generator parameters, telemetry snapshots (`get_telemetry()`), and indexed burst buffer reads (`get_burst_sample()`) across Core 0 and Core 1.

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
2. **Native 1000 Hz Sine Wave (`start_sine` / `stop_sine`)**: Computes `center + amp * sin(2π * freq * elapsed)` directly inside `guia_step_impl` every `1 ms` (`1000 Hz`), supporting finite cycles or continuous oscillation with zero serial jitter.
3. **Open-Loop Essay (`start_open_loop`)**: Captures up to `825` samples (`{time_ms, position_mm, velocity_mm_s, duty_pct}`) directly into `guia.burst_buffer` at each `step(self, dt)`:
   - **Active Brake (`mode = 0`)**: Drives at `ol_pwm_pct` (`1.0%–100.0%`) until `536.0 mm` (80% travel) or `7500 ms` timeout, then brakes.
   - **Coast-to-Stop (`mode = 1`)**: Drives at `ol_pwm_pct` until `ol_coast_pos_mm` (`50.0–536.0 mm`), drops effort to `0.0%`, and records until natural stop (`|vel| <= 2.0 mm/s` accumulated for `0.15 s` via `dt`), endstop guard (`650.0 mm`), buffer full, or `7500 ms` timeout.
4. **Status LED Patterns**: `IDLE` = solid ON; `MOVING` = 1 Hz (`500 ms`); `HOMING` = 2 Hz (`250 ms`); `OPEN_LOOP_TEST` = 4 Hz (`125 ms`); `EMERGENCY` = 5 Hz (`100 ms`).

### FreeRTOS Task Summary

| Task Name | Core | Priority | Stack | Period / Timing | Responsibilities |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `app_control_task_core1` | Core 1 | 10 (Highest) | 4096 B | `1 ms` (`1000 Hz` `vTaskDelayUntil`) | 10 ms E-Stop debounce, `guia.step(0.001f)` PID/Sine/Homing/Open-Loop, MCPWM drive |
| `app_supervision_task_core0` | Core 0 | 5 | 4096 B | Event/2 ms poll | `modbus.poll(2 ms)`, Start button 50 ms debounce, FSM, LED blink, 500 ms LCD refresh |
