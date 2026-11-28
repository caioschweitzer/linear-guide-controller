# Spec Delta

## Purpose

Defines the Level 1 Hardware Abstraction Layer (HAL) in Object-Oriented C (structs with direct function pointers as methods) for the ESP32-S3, encapsulating Digital I/O (`DIO`), PWM (`MCPWM`), Pulse Counter (`PCNT`), Hardware Timer (`Timer`), I2C Master (`I2C`), and Serial Communication (`USART`) without host simulation conditionals.

## ADDED Requirements

### Requirement: Object-Oriented C Struct Interface for HAL Peripherals
Each HAL module (`DIO`, `PWM`, `PCNT`, `Timer`, `I2C`, `USART`) SHALL be represented by a C `struct` containing both peripheral instance state/configuration and direct function pointers acting as object methods (receiving a pointer to the struct instance `self` as first argument). No `#ifdef HOST_TEST` blocks SHALL exist in the HAL.

#### Scenario: Instantiating and invoking a HAL peripheral method
- **WHEN** a upper-layer driver initializes a HAL object via its constructor/binder function
- **THEN** all function pointers in the struct SHALL be bound to concrete ESP-IDF implementations and invokable as `obj.method(&obj, ...)`

### Requirement: Digital Input and Output (HAL DIO)
The `HAL_DIO` object SHALL configure an ESP32-S3 GPIO pin as input or output with configurable internal pull-up/pull-down resistors and optional edge interrupt callback registration, and SHALL provide `.read(self)`, `.write(self, level)`, and `.toggle(self)` methods.

#### Scenario: Reading digital input state and triggering ISR callback
- **WHEN** a configured input pin changes logical level or is queried via `.read(self)`
- **THEN** `.read(self)` SHALL return the current boolean logic state of the pin and any registered edge interrupt callback SHALL execute in ISR context

### Requirement: Motor Pulse-Width Modulation (HAL PWM)
The `HAL_PWM` object SHALL encapsulate the ESP32-S3 MCPWM peripheral at a configurable carrier frequency (default 20 kHz) and provide `.init(self)` and `.set_duty(self, duty_pct)` methods accepting a duty cycle from `0.0%` to `100.0%`.

#### Scenario: Updating PWM duty cycle
- **WHEN** `.set_duty(self, duty_pct)` is called with a percentage value
- **THEN** the hardware comparator ticks SHALL be updated proportionally within `[0.0%, 100.0%]` clamping bounds

### Requirement: Quadrature Pulse Counter (HAL PCNT)
The `HAL_PCNT` object SHALL configure the ESP32-S3 hardware PCNT unit in X4 quadrature mode across two GPIO channels with hardware glitch filtering and `±30000` watchpoint overflow accumulation, providing `.init(self)`, `.get_count(self)`, and `.clear(self)` methods.

#### Scenario: Reading 32-bit accumulated quadrature counts across watchpoint overflows
- **WHEN** the quadrature encoder rotates beyond `±30000` hardware counts
- **THEN** `.get_count(self)` SHALL seamlessly return the 32-bit total count combining hardware counter value and watchpoint overflow accumulator

### Requirement: Periodic Hardware Timer (HAL Timer)
The `HAL_Timer` object SHALL encapsulate timing utilities and ESP32-S3 timer services, providing `.init(self)`, `.start(self, period_us)`, `.stop(self)`, and `.get_time_ms(self)` methods.

#### Scenario: Querying monotonic system timestamp
- **WHEN** `.get_time_ms(self)` is called
- **THEN** it SHALL return the current monotonic elapsed time in milliseconds

### Requirement: I2C Master Bus (HAL I2C)
The `HAL_I2C` object SHALL encapsulate the ESP32-S3 I2C Master controller (default 50 kHz clock) with bounded transaction timeouts and provide `.init(self)` and `.write_bytes(self, addr, data, len)` methods returning success or NACK/timeout status.

#### Scenario: Transmitting bytes to an I2C slave device
- **WHEN** `.write_bytes(self, addr, data, len)` is called
- **THEN** the HAL SHALL transmit the payload over the configured SDA/SCL pins and return `true` on ACK or `false` on NACK/bus timeout without blocking indefinitely

### Requirement: Serial Transceiver (HAL USART)
The `HAL_USART` object SHALL encapsulate the ESP32-S3 serial byte stream (native USB-Serial-JTAG or UART controller) and provide `.init(self)`, `.read(self, buf, max_len, timeout_ms)`, and `.write(self, buf, len, timeout_ms)` methods while suppressing ASCII log pollution on the binary communication channel.

#### Scenario: Reading and writing raw binary frames
- **WHEN** binary bytes arrive on the serial interface and `.read(...)` / `.write(...)` are invoked
- **THEN** the HAL SHALL transfer the exact byte sequence without injecting `ESP_LOG` ASCII text into the stream
