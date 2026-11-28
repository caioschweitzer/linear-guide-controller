# Spec Delta

## Purpose

Defines the Level 4 Application Layer (`main/app/`) in Object-Oriented C, managing the FreeRTOS concurrency boundary between `Aplicação` (Core 0) and `GuiaLinear` (Core 1), the system finite state machine (`IDLE`, `MOVING`, `HOMING`, `OPEN_LOOP_TEST`, `EMERGENCY`), hardware panel buttons (`Start`, `Emergency`, `Safety Enable`), `Display`/`Led` IHM, and `ModbusSlave` synchronization.

## ADDED Requirements

### Requirement: FreeRTOS Dual-Core Concurrency Boundary Between Application and GuiaLinear
The Application layer SHALL establish the FreeRTOS concurrency boundary between `Aplicação` and `GuiaLinear`:
- **Core 1 (100 Hz Real-Time Control Task, Priority 10)**: Steps `guia.step_100hz(&guia, 0.01f)` deterministically every `10 ms` and processes immediate hardware Emergency ISR task notifications.
- **Core 0 (Application Supervision, Modbus & IHM Tasks)**: Polls `ModbusSlave`, reads panel buttons (`Start`, `Emergency`, `Safety Enable`), manages the system state machine, exchanges thread-safe commands/telemetry with `GuiaLinear`, and updates `Display` and `Led`.

#### Scenario: Deterministic 100 Hz execution isolated from slow I2C and Modbus I/O
- **WHEN** the `Display` driver performs a slow I2C transfer or reconnect attempt on Core 0
- **THEN** the Core 1 task stepping `GuiaLinear` at 100 Hz SHALL continue executing every `10 ms` without jitter or blocking

### Requirement: System Finite State Machine and Setpoint Orchestration
The `AppController` object SHALL manage the 5 system states (`MACHINE_STATE_IDLE = 0`, `MACHINE_STATE_MOVING = 1`, `MACHINE_STATE_EMERGENCY = 2`, `MACHINE_STATE_HOMING = 3`, `MACHINE_STATE_OPEN_LOOP_TEST = 4`):
- Transition from `IDLE` to `MOVING`, `HOMING`, or `OPEN_LOOP_TEST` on Modbus command or rising edge of physical `Start` button (GPIO 11 toggles between `IDLE` and `MOVING`).
- Forward updated PID gains (`Kp`, `Ki`, `Kd`), position setpoints (`mm`), and open-loop configuration from `ModbusSlave` to `GuiaLinear`.
- Automatically return system state from `HOMING` or `OPEN_LOOP_TEST` to `IDLE` when `GuiaLinear` reports completion of the autonomous routine.

#### Scenario: Automatic transition back to IDLE upon GuiaLinear homing completion
- **WHEN** the system is in `MACHINE_STATE_HOMING` and `GuiaLinear` finishes zeroing on the Home sensor
- **THEN** `AppController` SHALL transition the system state to `MACHINE_STATE_IDLE` and publish `state = 0` to `ModbusSlave` and `Display`

### Requirement: Hardware and Software Emergency Stop Preemption
When the Emergency button `Botao` (GPIO 12, active-high ISR or level check) or Modbus emergency command (`CMD_SIMULATE_EMERGENCY = 99` / Coil Bit 1) is triggered, `AppController` SHALL immediately preempt any active state to `MACHINE_STATE_EMERGENCY`, command `GuiaLinear` to emergency brake, and block transitions out of `EMERGENCY` until the physical Emergency button is released and a `CMD_RESET` (or `CMD_STOP`) command is received.

#### Scenario: Hardware Emergency button preemption during movement
- **WHEN** GPIO 12 transitions to active-high while in `MACHINE_STATE_MOVING`
- **THEN** the ISR SHALL notify the Core 1 task to brake `GuiaLinear` within `< 1 ms`, set state to `MACHINE_STATE_EMERGENCY`, and reject any `Start` command while GPIO 12 remains active
