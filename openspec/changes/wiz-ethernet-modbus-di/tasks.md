# Tasks

## 1. Build Configuration & Dependencies

- [x] 1.1 Enable `espressif/w5500: '*'` in `main/idf_component.yml` and add `esp_driver_spi`, `esp_eth`, `esp_netif`, `esp_event` to `main/CMakeLists.txt`; verify `idf.py reconfigure` resolves `espressif/w5500` cleanly.
- [x] 1.2 Create `main/Kconfig.projbuild` with `choice MODBUS_TRANSPORT` (`MODBUS_TRANSPORT_RTU` default and `MODBUS_TRANSPORT_WIZ_TCP`) plus static IP / port defaults; verify `CONFIG_MODBUS_TRANSPORT_*` symbols appear in `sdkconfig` after `idf.py reconfigure`.

## 2. Level 1 HAL & Level 2 WIZ550io Ethernet Driver

- [x] 2.1 Implement `main/hal/spi.h/.c` (`spi_t` Padrão A wrapper for `SPI2_HOST` bus initialization with DMA); verify compilation with `idf.py build`.
- [x] 2.2 Implement `main/drivers/wiz_eth.h/.c` (`wiz_eth_t` composing `spi_t` + `dio_t` reset pin, W5500 MAC/PHY setup, static IPv4 config `192.168.1.100/24`, `ETH_EVENT`/`IP_EVENT` link tracking, and `get_netif()`); verify compilation with `idf.py build`.

## 3. Shared Modbus Contract & Dependency Injection

- [x] 3.1 Extract `main/drivers/modbus_regs.h` (4 register table structs `mb_holding_regs_t` [22], `mb_input_regs_t` [17], discrete/coil bits, `MB_CMD_*`, and `float_to_regs`/`regs_to_float` helpers) and define `main/drivers/modbus_if.h` (`modbus_if_t` Padrão A interface); verify zero duplicate register structs remain.
- [x] 3.2 Refactor `main/drivers/modbus.h/.c` into `main/drivers/modbus_rtu.h/.c` implementing `modbus_if_t` over `hal/usart_t`; verify `idf.py build` passes with `CONFIG_MODBUS_TRANSPORT_RTU=y`.
- [x] 3.3 Implement `main/drivers/modbus_tcp.h/.c` implementing `modbus_if_t` over `espressif/esp-modbus` TCP (`mbc_slave_create_tcp`) using injected `esp_netif_t *` and `poll()` event/register sync; verify `idf.py build` passes with `CONFIG_MODBUS_TRANSPORT_WIZ_TCP=y`.

## 4. Application Composition Root & Documentation

- [x] 4.1 Update `main/app/app_controller.h/.c` to accept `modbus_if_t *` in `app_controller_create(&g_app, mb_if)` and update `main/app/main.c` to instantiate and inject either `modbus_rtu_t` or `wiz_eth_t` + `modbus_tcp_t` based on `CONFIG_MODBUS_TRANSPORT_*`; verify clean `idf.py build` for both `RTU` and `WIZ_TCP` configs.
- [x] 4.2 Update `docs/03_software_architecture_freertos.md` and `docs/04_modbus_rtu_and_communication.md` to document the `hal/spi`, `wiz_eth_t`, `modbus_if_t` DI hierarchy, and `Kconfig` transport selection; verify all referenced file paths and symbols match the codebase.
