# Spec Delta

## Purpose

Defines the Level 2 Device Drivers Layer (`Motor`, `Encoder`, `Botao`, `Led`, `Display`, `ModbusSlave`) implemented in Object-Oriented C (structs with direct function pointers) operating exclusively through Level 1 HAL objects without direct ESP-IDF peripheral calls.

## ADDED Requirements

### Requirement: H-Bridge Motor Driver (DRV Motor)
The `Motor` driver struct SHALL compose one `HAL_PWM` object and two `HAL_DIO` objects (`IN1`, `IN2`) and expose `.init(self)`, `.set_effort(self, effort_pct)`, `.brake(self)`, and `.coast(self)` methods via function pointers. It SHALL protect against NaN/INF values, clamp effort to `[-100.0%, +100.0%]`, and apply passive short-brake (`IN1=0, IN2=0, PWM=0%`) during direction reversals.

#### Scenario: Commanding signed motor effort and braking
- **WHEN** `.set_effort(self, -60.0f)` is called followed by `.brake(self)`
- **THEN** the driver SHALL set reverse direction on `IN1/IN2` with `60.0%` PWM duty via `HAL_DIO` and `HAL_PWM`, and subsequently force `IN1=0, IN2=0` and `0.0%` duty on `.brake(self)`

### Requirement: Quadrature Encoder Driver (DRV Encoder)
The `Encoder` driver struct SHALL compose a `HAL_PCNT` object and expose `.init(self)`, `.get_pulses(self)`, and `.reset(self)` methods via function pointers, supporting configurable direction sign inversion.

#### Scenario: Reading and zeroing encoder pulse count
- **WHEN** `.reset(self)` is called
- **THEN** the underlying `HAL_PCNT` counter SHALL be cleared to `0` and subsequent `.get_pulses(self)` calls SHALL return counts relative to the new zero reference

### Requirement: Digital Button and Sensor Driver (DRV Botao)
The `Botao` driver struct SHALL compose a `HAL_DIO` object with configurable active polarity (active-high or active-low) and expose `.init(self)`, `.is_pressed(self)`, and `.attach_isr(self, callback, ctx)` methods via function pointers.

#### Scenario: Evaluating logical activation across active-high and active-low sensors
- **WHEN** `.is_pressed(self)` is called on a button or endstop sensor
- **THEN** it SHALL return `true` when the physical pin level matches the configured active polarity (e.g., active-high for Home GPIO 37, Start GPIO 11, and Emergency GPIO 12)

### Requirement: Status Indicator LED Driver (DRV Led)
The `Led` driver struct SHALL compose a `HAL_DIO` object and expose `.init(self)`, `.set(self, on)`, `.toggle(self)`, and `.update_blink(self, period_ms, now_ms)` non-blocking methods via function pointers.

#### Scenario: Non-blocking periodic LED blinking
- **WHEN** `.update_blink(self, 100, now_ms)` is called periodically
- **THEN** the LED SHALL toggle its output state every `100 ms` without blocking the calling task

### Requirement: 16x2 I2C LCD Display Driver (DRV Display)
The `Display` driver struct SHALL compose a `HAL_I2C` object to drive an HD44780 16x2 LCD via PCF8574 backpack (4-bit nibble mode at `0x27`) with automatic reconnection on I2C bus failure, exposing `.init(self)` and `.write_lines(self, line1, line2, now_ms)` methods via function pointers.

#### Scenario: Resilient display update after temporary I2C disconnection
- **WHEN** an I2C write fails with NACK and the bus is reconnected later
- **THEN** `.write_lines(...)` SHALL mark the display disconnected, attempt non-blocking re-initialization after a cooldown interval, and resume updating both 16-character lines

### Requirement: Modbus RTU Slave Protocol Driver (DRV ModbusSlave)
The `ModbusSlave` driver struct SHALL compose a `HAL_USART` object and maintain the Holding Registers (`0x0000..0x000E`), Input Registers (`0x0000..0x0010`), Discrete Inputs (`0x0000..0x0002`), and Coils (`0x0000..0x0002`) with IEEE 754 Big-Endian Float32 serialization and CRC-16 (`0xA001`) validation. It SHALL expose `.init(self)`, `.poll(self)`, and register access methods without directly mutating application state machines or safety GPIOs.

#### Scenario: Processing Modbus RTU Function Codes over HAL USART
- **WHEN** a valid Modbus RTU frame (`FC 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x10`) for Slave ID `1` is read via `.poll(self)`
- **THEN** the driver SHALL update or read its internal register map and transmit the CRC-validated response frame via `HAL_USART`
