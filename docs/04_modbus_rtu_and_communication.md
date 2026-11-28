# Chapter 4: Industrial Modbus RTU (USB) Protocol Specification

## 1. Protocol Overview

The controller implements a transport-agnostic Modbus slave contract (`main/drivers/modbus_if.h` + `main/drivers/modbus_regs.h`) with compile-time Dependency Injection via `main/Kconfig.projbuild` (`CONFIG_MODBUS_TRANSPORT_RTU` or `CONFIG_MODBUS_TRANSPORT_WIZ_TCP`). `app_controller_t` receives `modbus_if_t *` from `main/app/main.c` and operates identically over either:
- **USB Serial RTU (`modbus_rtu_t`)**: Pure RTU slave over `main/hal/usart.h/.c` (ESP32-S3 native USB Serial JTAG, `115200 8N1`).
- **WIZ550io Ethernet TCP (`modbus_tcp_t`)**: `espressif/esp-modbus` TCP slave (`port 502`) using an injected `esp_netif_t *` from `main/drivers/wiz_eth.h/.c` (`hal/spi.h/.c` + `hal/dio.h/.c`, static IP `192.168.1.100/24`).

| Parameter | Configuration |
| :--- | :--- |
| **Interface** | Modbus RTU over Native USB Serial JTAG (`GPIO 19` / `GPIO 20`) |
| **Serial Parameters** | `115200 bps`, 8 data bits, No parity, 1 stop bit (`8N1`) |
| **Default Slave ID** | `1` (`0x01`) |
| **Supported Function Codes** | FC 0x01 (Read Coils), FC 0x02 (Read Discrete Inputs), FC 0x03 (Read Holding Regs), FC 0x04 (Read Input Regs), FC 0x05 (Write Single Coil), FC 0x06 (Write Single Reg), FC 0x10 (Write Multiple Regs) |
| **Console Logging** | Suppressed (`ESP_LOG_NONE` in `hal/usart.c`) to keep binary RTU frames clean |

---

## 2. Driver Architecture & Initialization Flow

```text
  app_controller.init()
       │
       └─ modbus.init(&modbus)
            └─ usart.init(&usart)
                 ├─ esp_log_level_set("*", ESP_LOG_NONE)
                 └─ usb_serial_jtag_driver_install(1024B RX/TX)

  app_supervision_task_core0 (Core 0)
       ├─ modbus.poll(&modbus, 2 ms)    // Reads RX bytes, validates CRC-16, answers master
       ├─ modbus.pop_command()          // Consumes Holding Reg 0x0002 command
       ├─ modbus.get_setpoint() / get_pid_gains() / get_open_loop_config() / get_sine_config()
       ├─ modbus.set_setpoint_readback()// Mirrors live sine setpoint to 0x0000..0x0001
       ├─ modbus.set_telemetry(...)     // Publishes pos, vel, duty, state, discrete bits, LED
       └─ modbus.set_burst_sample(...)  // Publishes indexed sample from guia_linear_t
```

---

## 3. Complete Modbus 4-Table Register Map

### 3.1 Coils (Binary Read/Write — FC 0x01 / FC 0x05)

| Address | Name | Description | Access |
| :--- | :--- | :--- | :--- |
| `0x0000` | `Status LED` | Reflects Status LED state (`GPIO 7`). `1` = ON, `0` = OFF. | R/W |
| `0x0001` | `Remote E-Stop` | Write `1` to trigger Remote Emergency Stop (auto-cleared on pop). | Write-Only |
| `0x0002` | `Remote Start` | Write `1` to trigger Remote Start transition to `MOVING` (auto-cleared on pop). | Write-Only |

### 3.2 Discrete Inputs (Binary Read-Only — FC 0x02)

| Address | Name | Description | Access |
| :--- | :--- | :--- | :--- |
| `0x0000` | `E-Stop Button` | Physical Emergency Button (`GPIO 12`, Active-HIGH). `1` = Pressed/Active, `0` = Normal. | Read-Only |
| `0x0001` | `Start Button` | Physical Start Button (`GPIO 11`, Active-HIGH). `1` = Pressed, `0` = Normal. | Read-Only |
| `0x0002` | `Safety Enable` | Safety Enable Line (`GPIO 13`). `1` = Active, `0` = Inactive. | Read-Only |
| `0x0003` | `Home Sensor` | Home Sensor (`GPIO 37`, NC to GND + Pull-Up). `1` = Home Detected, `0` = Clear. | Read-Only |

### 3.3 Holding Registers (Word Read/Write — FC 0x03 / FC 0x06 / FC 0x10)

| Address | Parameter | Format | Unit / Values | Description |
| :--- | :--- | :--- | :--- | :--- |
| `0x0000` – `0x0001` | `position_setpoint` | Float32 (Big-Endian) | mm | Target linear position setpoint (`0.0` to `670.0` mm). |
| `0x0002` | `command` | uint16 | Enumerated | `1` = START, `2` = STOP, `3` = RESET, `4` = HOME, `5` = OPEN_LOOP_TEST, `6` = SINE_START, `7` = SINE_STOP, `99` = EMERGENCY |
| `0x0003` – `0x0004` | `kp` | Float32 (Big-Endian) | Dimensionless | Proportional Gain $K_p$ (Default: `2.0`, 6 decimal places in UI). |
| `0x0005` – `0x0006` | `ki` | Float32 (Big-Endian) | 1/s | Integral Gain $K_i$ (Default: `0.5`, 6 decimal places in UI). |
| `0x0007` – `0x0008` | `kd` | Float32 (Big-Endian) | s | Derivative Gain $K_d$ (Default: `0.05`, 6 decimal places in UI). |
| `0x0009` | `burst_read_index` | uint16 | `0` – `824` | Sample index to expose in burst Input Registers (`0x0009`–`0x0010`). |
| `0x000A` – `0x000B` | `open_loop_pwm` | Float32 (Big-Endian) | % | Open-loop step PWM level (`1.0` to `100.0 %`, Default: `100.0`). |
| `0x000C` | `open_loop_mode` | uint16 | Enumerated | `0` = Active Brake (`536 mm`), `1` = Coast-to-Stop (Default: `0`). |
| `0x000D` – `0x000E` | `open_loop_coast_pos_mm` | Float32 (Big-Endian) | mm | Step-down to `0%` threshold in Coast mode (`50.0` to `536.0` mm, Default: `400.0`). |
| `0x000F` – `0x0010` | `sine_center_mm` | Float32 (Big-Endian) | mm | Native sine-wave center position (`0.0` to `670.0` mm, Default: `250.0`). |
| `0x0011` – `0x0012` | `sine_amp_mm` | Float32 (Big-Endian) | mm | Native sine-wave amplitude (`0.0` to `335.0` mm, Default: `100.0`). |
| `0x0013` – `0x0014` | `sine_freq_hz` | Float32 (Big-Endian) | Hz | Native sine-wave frequency (`0.0` to `10.0` Hz, Default: `0.25`). |
| `0x0015` | `sine_cycles` | uint16 | Count | Number of sine cycles (`0` = continuous, Default: `0`). |

### 3.4 Input Registers (Word Read-Only — FC 0x04)

| Address | Parameter | Format | Unit / Values | Description |
| :--- | :--- | :--- | :--- | :--- |
| `0x0000` – `0x0001` | `current_position` | Float32 (Big-Endian) | mm | Real-time position from `guia_linear_t`. |
| `0x0002` – `0x0003` | `current_velocity` | Float32 (Big-Endian) | mm/s | EMA-filtered linear velocity from `guia_linear_t`. |
| `0x0004` – `0x0005` | `duty_cycle` | Float32 (Big-Endian) | % | Applied motor effort (`-100.0` to `+100.0`). |
| `0x0006` | `machine_state` | uint16 | Enumerated | `0` = IDLE, `1` = MOVING, `2` = EMERGENCY, `3` = HOMING, `4` = OPEN_LOOP_TEST |
| `0x0007` | `burst_status` | uint16 | Enumerated | `0` = IDLE, `1` = CAPTURING, `2` = READY, `3` = ABORTED |
| `0x0008` | `burst_sample_count` | uint16 | Count | Total recorded samples in `guia.burst_buffer` (`0` to `825`). |
| `0x0009` – `0x000A` | `sample_time_ms` | uint32 | ms | Relative timestamp of sample at `burst_read_index`. |
| `0x000B` – `0x000C` | `sample_pos_mm` | Float32 (Big-Endian) | mm | Position of sample at `burst_read_index`. |
| `0x000D` – `0x000E` | `sample_vel_mm_s` | Float32 (Big-Endian) | mm/s | Velocity of sample at `burst_read_index`. |
| `0x000F` – `0x0010` | `sample_duty_pct` | Float32 (Big-Endian) | % | Applied PWM duty of sample at `burst_read_index`. |

---

## 4. Communication Data Flow (USB RTU)

```text
 [ SCADA / Host ]         [ Core 0: AppSupervision / modbus_t ]      [ Core 1: guia_linear_t ]
        │                                   │                                    │
        │── FC 0x10 Write Setpoint (USB) ──▶│                                    │
        │                                   │── CRC-16 OK, update holding regs   │
        │◄─ FC 0x10 ACK (USB) ──────────────│                                    │
        │                                   │── guia.set_setpoint(&guia, sp) ───▶│ (portMUX lock)
        │                                   │                                    │── step(&guia, 0.001f)
        │                                   │                                    │   Control Blocks → ServoMotor
        │                                   │◄─ tel = guia.get_telemetry(&guia) ─│ (portMUX lock)
        │── FC 0x04 Read Telemetry (USB) ──▶│                                    │
        │◄─ Input Regs 0x0000..0x0010 ──────│                                    │
```

---

## 5. Supervisory SCADA Python Client (`tools/supervisory/`)

The Python supervisory application communicates using `pymodbus.ModbusSerialClient` over the ESP32-S3 USB Serial JTAG port:

| UI Control | Default | Description |
| :--- | :--- | :--- |
| **Serial** | `/dev/ttyACM0` (auto-detected) | USB Serial JTAG / UART port of the ESP32-S3 |
| **Baud** | `115200` | Serial baudrate (`8N1`) |
| **Slave ID** | `1` | Modbus slave unit ID |

### Key Supervisory Capabilities
- **Telemetry & Visualization**: Digital display cards (Position, Velocity, Duty, Setpoint), Dark/Light mode toggle, configurable plot buffer (`max_points`), Clear Graphs button, and `6`-decimal PID gain inputs.
- **Polling & Coalescing**: `ModbusWorker` runs at **100 Hz** (`10 ms`), coalescing queued setpoints, reading `Input Registers` every cycle (`100 Hz`), and decimating `Holding` / `Discrete` / `Coils` reads every 5 cycles (`20 Hz`).
- **Open-Loop Identification**: Configurable step PWM (`1.0%–100.0%`), mode selector (**Freio Ativo** vs **Parada Natural / Coast-to-Stop** with configurable cut position `50.0–536.0 mm`), automated $N$-curve sequential collection (with `MB_CMD_HOME` between runs), and CSV export (raw or normalized).
- **Closed-Loop Sine Wave Trajectory**: Sends `0x000F`–`0x0015` + `MB_CMD_SINE_START` (`6`) / `MB_CMD_SINE_STOP` (`7`) so the ESP32-S3 computes the sinusoidal trajectory natively at **1000 Hz** (`1 ms`) with zero USB-serial jitter.
- **Auto-Reconnect**: `ModbusWorker` retries `client.connect()` every 2 seconds on serial disconnect while connected mode is active.
