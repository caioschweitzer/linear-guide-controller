# Spec Delta

## Purpose

Defines modular C block functions (`main/blocos/`) that mimic control engineering block diagrams wire-by-wire (summing junctions, proportional gains, clamps, deadbands, anti-windup integrators, time derivatives, EMA low-pass filters, and actuator saturation).

## ADDED Requirements

### Requirement: Stateless Algebraic Control Blocks
The block library SHALL provide pure C functions for stateless signal operations:
- `blk_sum(float a, float b)` and `blk_sum3(float a, float b, float c)` for summing junctions
- `blk_gain(float input, float gain)` for proportional scaling and kinematic unit conversion
- `blk_clamp(float input, float min_val, float max_val)` for signal boundary limiting
- `blk_deadband(float error, float threshold)` that returns `0.0f` when `|error| <= threshold` and `error` otherwise
- `blk_saturation(float input, float min_val, float max_val, bool *out_is_saturated)` that clamps the output and sets `*out_is_saturated = true` whenever the input exceeds `[min_val, max_val]`

#### Scenario: Signal clamping and saturation flag generation
- **WHEN** `blk_saturation(125.0f, -100.0f, 100.0f, &sat)` is called
- **THEN** it SHALL return `100.0f` and set `sat = true`

### Requirement: Stateful Anti-Windup Integrator Block
The block library SHALL provide `blk_integrator_t` state struct and `blk_integrator_reset(...)` / `blk_integrator_aw(blk_integrator_t *state, float input, float ki, float dt, bool is_saturated)` functions. The integrator SHALL freeze accumulation when `is_saturated` is `true` or `dt <= 0.0001f`, and zero its accumulator when `ki == 0.0f`.

#### Scenario: Freezing integral accumulation during actuator saturation
- **WHEN** `blk_integrator_aw(...)` is called while `is_saturated` is `true`
- **THEN** the internal integral accumulator SHALL remain unchanged to prevent integral windup

### Requirement: Stateful Time Derivative Block
The block library SHALL provide `blk_derivative_t` state struct and `blk_derivative_reset(...)` / `blk_derivative(blk_derivative_t *state, float measurement, float dt)` functions. On its first execution cycle after reset (or when `dt <= 0.0001f`), it SHALL return `0.0f` and store the current measurement to prevent startup derivative kick.

#### Scenario: First-cycle derivative kick suppression
- **WHEN** `blk_derivative(...)` is invoked for the first time after reset with a non-zero measurement
- **THEN** it SHALL return `0.0f` and initialize its previous sample memory to the current measurement

### Requirement: Stateful 1st-Order Exponential Moving Average (EMA) Low-Pass Filter Block
The block library SHALL provide `blk_ema_t` state struct and `blk_ema_reset(...)` / `blk_lowpass_ema(blk_ema_t *state, float input, float alpha)` functions implementing `y[k] = alpha * x[k] + (1.0f - alpha) * y[k-1]` for `0.0f < alpha <= 1.0f`.

#### Scenario: Filtering high-frequency derivative signal noise
- **WHEN** a step change in input is passed to `blk_lowpass_ema` with `alpha = 0.2f`
- **THEN** the block output SHALL exponentially converge toward the input without high-frequency spikes
