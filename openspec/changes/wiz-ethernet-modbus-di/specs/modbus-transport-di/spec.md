# Spec Delta

## Purpose

Decouple the application controller from a fixed Modbus physical transport by defining a transport-agnostic Modbus slave contract and compile-time dependency injection between USB Serial RTU and WIZ550io Ethernet TCP.

## ADDED Requirements

### Requirement: Transport-agnostic Modbus slave contract
The application controller SHALL interact with the Modbus slave exclusively through an abstract interface contract that exposes identical command, setpoint, PID gain, open-loop configuration, native sine-wave configuration, telemetry, and burst-sample operations regardless of whether USB RTU or Ethernet TCP is active.

#### Scenario: Identical 4-table register map across transports
- **WHEN** the firmware is built with either USB RTU or WIZ550io Ethernet TCP selected
- **THEN** the Modbus slave exposes the same 4-table register map (`22` holding registers `0x0000`–`0x0015`, `17` input registers `0x0000`–`0x0010`, `4` discrete inputs, and `3` coils) with identical Big-Endian IEEE 754 Float32 encoding and command codes (`1`–`7`, `99`).

#### Scenario: Application FSM independence from transport
- **WHEN** a Modbus master issues `START`, `STOP`, `RESET`, `HOME`, `OPEN_LOOP_TEST`, `SINE_START`, `SINE_STOP`, or `EMERGENCY` over the active transport
- **THEN** the application executes the exact same state transition and 1000 Hz control behavior without transport-specific conditional logic in the application controller.

### Requirement: Compile-time transport selection via Kconfig
The build system SHALL provide a compile-time configuration option to select either USB Serial RTU or WIZ550io Ethernet TCP as the active Modbus slave transport, instantiating and injecting only the selected transport at system startup.

#### Scenario: USB RTU transport selected
- **WHEN** the project is configured with USB RTU transport enabled
- **THEN** the firmware initializes only the USB Serial JTAG RTU slave (`115200 8N1`, Slave ID `1`) and does not initialize SPI2 or the W5500 Ethernet stack.

#### Scenario: WIZ550io Ethernet TCP transport selected
- **WHEN** the project is configured with WIZ550io Ethernet TCP transport enabled
- **THEN** the firmware initializes the W5500 Ethernet interface and starts the Modbus TCP slave on port `502` (Slave ID `1`) without suppressing or hijacking console UART/USB logs for binary RTU framing.
