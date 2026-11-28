# Proposal

## Why

The `refactor/layered-oo-c` branch currently hardcodes `app_controller_t` to a concrete `modbus_t` struct that embeds `usart_t` (USB Serial JTAG Modbus RTU) by value, preventing the firmware from using the WIZ550io (W5500) Ethernet Modbus TCP transport from `master`. Introducing proper 4-layer Dependency Injection (`modbus_if_t`) and a clean HAL/Driver split (`hal/spi` + `drivers/wiz_eth` + `drivers/modbus_tcp`) lets the application switch between USB Modbus RTU and WIZ550io Modbus TCP at compile time without changing `app_controller_t` or `guia_linear_t`.

## What Changes

- Add a generic SPI Master bus peripheral wrapper in Level 1 HAL (`main/hal/spi.h/.c`) for MCU SPI2 hardware.
- Add a Level 2 external Ethernet chip driver (`main/drivers/wiz_eth.h/.c`) for WIZ550io (W5500) using `hal/spi` + `hal/dio` (reset pin) + `esp_eth` + `esp_netif` with configurable static IP (`192.168.1.100/24`, GW `192.168.1.1`).
- Extract shared 4-table Modbus register definitions (`holding` 22 regs, `input` 17 regs, `discrete`, `coils`), `MB_CMD_*` constants, and IEEE 754 float conversion helpers into `main/drivers/modbus_regs.h`.
- Introduce an abstract Padrão A Modbus slave interface (`main/drivers/modbus_if.h`) so `app_controller_t` receives `modbus_if_t *` via dependency injection in `app_controller_create()`.
- Refactor the existing USB RTU implementation into `main/drivers/modbus_rtu.h/.c` implementing `modbus_if_t` over `hal/usart`.
- Add `main/drivers/modbus_tcp.h/.c` implementing `modbus_if_t` over `espressif/esp-modbus` TCP using an injected `esp_netif_t *` from `wiz_eth_t`.
- Add `main/Kconfig.projbuild` to select `CONFIG_MODBUS_TRANSPORT_RTU` or `CONFIG_MODBUS_TRANSPORT_WIZ_TCP` at compile time in `main/app/main.c` (and enable `espressif/w5500` in `main/idf_component.yml`).

## Capabilities

### New Capabilities
- `modbus-transport-di`: Abstract `modbus_if_t` interface, shared `modbus_regs.h` 4-table map, compile-time `Kconfig` transport selection, and dependency injection into `app_controller_t` supporting both `modbus_rtu_t` and `modbus_tcp_t`.
- `wiz5500-ethernet-driver`: Level 1 `hal/spi` bus abstraction and Level 2 `wiz_eth_t` driver for WIZ550io (W5500) Ethernet MAC/PHY initialization, static IP configuration, link status, and `esp_netif_t *` injection.

### Modified Capabilities
<!-- No existing spec requirements are modified; all existing Modbus register semantics and control behaviors are preserved. -->

## Impact

- **HAL (`main/hal/`)**: New `spi.h/.c`; `CMakeLists.txt` adds `esp_driver_spi`.
- **Drivers (`main/drivers/`)**: New `modbus_regs.h`, `modbus_if.h`, `modbus_rtu.h/.c`, `modbus_tcp.h/.c`, `wiz_eth.h/.c` (replacing monolithic `modbus.h/.c`).
- **Application (`main/app/`)**: `app_controller_t` accepts `modbus_if_t *` in `app_controller_create()`; `main.c` acts as the Composition Root selected by `Kconfig`.
- **Dependencies (`main/idf_component.yml`, `main/CMakeLists.txt`)**: Adds `espressif/w5500`, `esp_eth`, `esp_netif`, `esp_event`, `esp_driver_spi`.
- **Supervisory (`tools/supervisory/`)**: Can connect to either `/dev/ttyACM0` (RTU) or `192.168.1.100:502` (TCP) depending on the flashed transport, or keep supporting the active branch's transport.
