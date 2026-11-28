# Design

## Context

See [proposal.md](proposal.md) for motivation. On `refactor/layered-oo-c`, the firmware follows a strict 4-layer Padrão A OO-C architecture (`hal/` → `drivers/` → `maquina/` → `app/`) with FreeRTOS pinned across Core 0 (supervision/I/O) and Core 1 (1000 Hz control loop). Currently, `app_controller_t` embeds `modbus_t` by value, and `modbus_t` embeds `usart_t` by value.

## Goals / Non-Goals

**Goals:**
- Preserve strict 4-layer boundaries: internal MCU peripherals (`spi_t`) live in `main/hal/`, external chips (`wiz_eth_t`) and protocol implementations (`modbus_rtu_t`, `modbus_tcp_t`) live in `main/drivers/`.
- Inject `modbus_if_t *` into `app_controller_create(&g_app, mb_if)` from `main/app/main.c` (Composition Root) so `app_controller_t` has zero transport-specific `#ifdef`s.
- Inject `esp_netif_t *` from `wiz_eth_t` into `modbus_tcp_t` so the TCP slave is decoupled from the physical network hardware (allowing future reuse with Wi-Fi or other netifs).
- Share `modbus_regs.h` (all 4 register tables, `MB_CMD_*` constants, and Float32 helpers) across both transports with zero duplication.
- Select transport at compile time via `main/Kconfig.projbuild` (`CONFIG_MODBUS_TRANSPORT_RTU` vs `CONFIG_MODBUS_TRANSPORT_WIZ_TCP`).

**Non-Goals:**
- Runtime hot-switching between USB RTU and Ethernet TCP without reboot.
- Modifying `guia_linear_t`, `servo_motor_t`, or `control_blocks.c` behavior.
- Adding Wi-Fi station support in this change (can be plugged into `modbus_tcp_t` later via `esp_netif_t *`).

## Decisions

### 1. Padrão A Interface (`modbus_if_t`) via `void *ctx` + function pointers
- **Choice:** Define `modbus_if_t` in `main/drivers/modbus_if.h` containing `void *ctx` and function pointers matching the existing `modbus_t` methods (`init`, `poll`, `pop_command`, `pop_remote_emergency`, `pop_remote_start`, `get_setpoint`, `get_pid_gains`, `get_open_loop_config`, `get_sine_config`, `set_setpoint_readback`, `get_burst_read_index`, `set_telemetry`, `set_burst_sample`). Both `modbus_rtu_t` and `modbus_tcp_t` embed a `modbus_if_t iface` member (or expose `as_if(&impl)`), initialized in `*_create()`.
- **Rationale:** Matches Padrão A used everywhere else in `main/`, requires zero heap allocation, and lets `app_controller_t` call `self->modbus->poll(self->modbus->ctx, ...)` uniformly.
- **Alternative considered:** `#ifdef` inside `modbus.c` — rejected because it violates Single Responsibility, couples `usart_t` and `w5500` in one file, and prevents clean DI.

### 2. HAL vs Driver separation for WIZ550io (`hal/spi` vs `drivers/wiz_eth`)
- **Choice:** `main/hal/spi.h/.c` initializes only the ESP32-S3 `SPI2_HOST` bus (`SCLK`, `MOSI`, `MISO`). `main/drivers/wiz_eth.h/.c` owns the external W5500 chip: `hal/spi` + `hal/dio` (reset `GPIO 9`), `esp_eth_mac_new_w5500`, `esp_eth_phy_new_w5500`, `esp_netif` static IP (`192.168.1.100/24`), and `get_netif()`.
- **Rationale:** Strictly honors the project's HAL = internal MCU silicon, Driver = external IC/device rule.

### 3. Unified `poll(ctx, timeout_ms)` semantics across RTU and TCP
- **Choice:** In `modbus_rtu_t`, `poll(ctx, 2)` reads `usart_t` bytes, validates CRC-16, and writes the RTU response. In `modbus_tcp_t`, `esp-modbus` (`mbc_slave_create_tcp`) runs its own internal LwIP server task, so `poll(ctx, timeout_ms)` calls `mbc_slave_check_event` (non-blocking/short wait) and executes `modbus_regs` synchronization/validation — eliminating the need for a separate `ModbusSlaveTask` in `modbus_tcp.c`.
- **Rationale:** Keeps `app_supervision_task_core0` identical for both transports.

### 4. Compile-time selection in `main.c` via `Kconfig.projbuild`
- **Choice:** `main/Kconfig.projbuild` defines a `choice MODBUS_TRANSPORT` (`MODBUS_TRANSPORT_RTU` default or `MODBUS_TRANSPORT_WIZ_TCP`). `main/app/main.c` instantiates the selected static objects (`s_mb_rtu` or `s_wiz_eth` + `s_mb_tcp`) and passes `&...iface` to `app_controller_create(&g_app, mb_if)`.
- **Rationale:** Avoids wasting RAM/Flash on LwIP/W5500 when using USB RTU, and avoids initializing W5500 SPI when the Ethernet module is not plugged in.

## Risks / Trade-offs

- **[Risk] WIZ550io 3.3V power draw (~130–180 mA) when `WIZ_TCP` is selected on weak buck converters** → Compile-time `Kconfig` ensures SPI/W5500 is only initialized when `MODBUS_TRANSPORT_WIZ_TCP` is chosen; hardware decoupling remains documented.
- **[Risk] `esp-modbus` 2.1.3 TCP descriptor sizing** → `holding_regs_t` must remain packed/contiguous `uint16_t` fields (`sizeof(mb_holding_regs_t) == 22 * 2`) matching `modbus_regs.h`.
- **[Risk] `usart.c` sets `ESP_LOG_NONE` for binary RTU frames** → Only `modbus_rtu_t` initializes `usart_t`; in `WIZ_TCP` mode, USB Serial JTAG remains available for normal `ESP_LOG*` diagnostics.
