# Spec Delta

## Purpose

Defines the Level 3 Machine Abstraction Layer (`main/maquina/`) in Object-Oriented C, comprising `ServoMotor` (raw/angular motor + encoder composition) and `GuiaLinear` (linear axis composing `ServoMotor`, Home sensor `Botao`, wire-by-wire Control Block functions, autonomous Homing, Open-Loop Step Identification in Brake/Coast modes, and 100 Hz Burst Buffer recording).

## ADDED Requirements

### Requirement: Raw/Angular ServoMotor Machine Object
The `ServoMotor` struct SHALL compose a `Motor` driver and an `Encoder` driver and expose function-pointer methods `.init(self)`, `.set_effort(self, effort_pct)`, `.brake(self)`, `.coast(self)`, `.get_pulses(self)`, and `.zero_encoder(self)`. `ServoMotor` SHALL operate exclusively in raw effort (`-100.0%..+100.0%`) and raw quadrature pulse counts without linear geometry knowledge.

#### Scenario: Commanding actuator effort and reading raw feedback
- **WHEN** `.set_effort(self, 50.0f)` and `.get_pulses(self)` are invoked on `ServoMotor`
- **THEN** `ServoMotor` SHALL forward the effort command to its internal `Motor` driver and return the 32-bit pulse count from its internal `Encoder` driver

### Requirement: Linear Guide Closed-Loop Control via Block Functions
The `GuiaLinear` struct SHALL compose a `ServoMotor`, a Home sensor `Botao` (GPIO 37), and stateful control block instances (`blk_derivative_t`, `blk_ema_t`, `blk_integrator_t`). At every 100 Hz step (`dt = 0.01s`), `GuiaLinear` SHALL compute position (`mm`) and filtered velocity (`mm/s`) using block functions (`blk_gain`, `blk_derivative`, `blk_lowpass_ema`) and, when in closed-loop positioning mode, compute motor effort through the chained block diagram (`blk_clamp [0..670 mm]` -> `blk_sum` -> `blk_deadband` -> parallel `P / I_aw / D_filtered` -> `blk_sum3` -> `blk_saturation [-100..+100%]`).

#### Scenario: Executing one 100 Hz closed-loop positioning cycle
- **WHEN** `guia.step_100hz(&guia, 0.01f)` executes in closed-loop mode toward a target setpoint
- **THEN** `GuiaLinear` SHALL evaluate the block diagram chain in sequence and apply the resulting saturated effort to `ServoMotor`

### Requirement: Autonomous Homing Execution in GuiaLinear
When commanded to perform homing via `.start_homing(self)`, `GuiaLinear` SHALL reset its PID blocks, drive `ServoMotor` in reverse (`-60.0%` effort) during `.step_100hz(...)`, and monitor its Home sensor `Botao`. Upon Home sensor activation, `GuiaLinear` SHALL immediately apply `.brake()` on `ServoMotor`, zero the encoder via `.zero_encoder()`, reset kinematics/filter blocks to `0.0 mm`, and transition its internal activity status to idle/completed.

#### Scenario: Reaching the Home sensor during homing
- **WHEN** the Home sensor `Botao` reports `is_pressed() == true` while `GuiaLinear` is homing
- **THEN** `GuiaLinear` SHALL brake the motor, zero the encoder and position telemetry to `0.0 mm`, and report homing completion to the Application layer

### Requirement: Autonomous Open-Loop Essay and 100 Hz Burst Buffer Capture in GuiaLinear
When commanded to start an open-loop essay via `.start_open_loop(self, pwm_pct, mode, coast_pos_mm)`, `GuiaLinear` SHALL reset its internal `825`-sample `burst_buffer_t` (`BURST_STATUS_CAPTURING`) and, at each 100 Hz cycle (`.step_100hz`), record `{time_ms, position_mm, velocity_mm_s, duty_pct}` directly into the burst buffer while executing either:
- **Brake mode (`OPEN_LOOP_MODE_BRAKE`)**: drive at `pwm_pct` until `position_mm >= 536.0 mm` (80% of 670 mm travel), then brake and mark `BURST_STATUS_READY` (or `BURST_STATUS_ABORTED` on `7500 ms` timeout).
- **Coast mode (`OPEN_LOOP_MODE_COAST`)**: drive at `pwm_pct` until `position_mm >= coast_pos_mm`, then set `0.0%` coasting effort while continuing 100 Hz recording until velocity remains within `|v| <= 2.0 mm/s` for 15 consecutive ticks (`150 ms`), endstop guard (`650.0 mm`) is reached, buffer fills (`825` samples), or timeout (`7500 ms`) occurs, marking `BURST_STATUS_READY`.

#### Scenario: Capturing 100 Hz samples during coast-to-stop open-loop identification
- **WHEN** `GuiaLinear` executes an open-loop test in `COAST` mode and passes `coast_pos_mm`
- **THEN** `GuiaLinear` SHALL cut motor effort to `0.0%` without active braking, continue appending 100 Hz samples to its internal burst buffer until natural stop (`150 ms` at `|v| <= 2.0 mm/s`), and transition burst status to `BURST_STATUS_READY`
