# Spec Delta

## Purpose

Provide a clean hardware abstraction for the ESP32-S3 SPI bus and an external WIZ550io (W5500) Ethernet driver capable of bringing up a static-IP network interface for TCP services.

## ADDED Requirements

### Requirement: Generic MCU SPI bus abstraction
The HAL layer SHALL provide a generic SPI master bus abstraction for internal ESP32-S3 SPI peripherals without embedding external chip-specific logic.

#### Scenario: SPI2 bus initialization for external peripherals
- **WHEN** an external SPI device driver requests initialization of `SPI2_HOST` with configured `SCLK`, `MOSI`, and `MISO` pins
- **THEN** the HAL initializes the SPI bus with DMA enabled and reports `ESP_OK` (or an explicit error code on invalid configuration).

### Requirement: WIZ550io (W5500) Ethernet driver with static IP
The driver layer SHALL provide a WIZ550io (W5500) Ethernet driver that performs hardware reset sequencing, initializes the W5500 MAC/PHY over the SPI bus, disables DHCP, applies static IPv4 settings (`192.168.1.100`, netmask `255.255.255.0`, gateway `192.168.1.1` by default), and exposes the resulting network interface handle and link status.

#### Scenario: Successful Ethernet bring-up and static IP assignment
- **WHEN** the WIZ550io driver is initialized with valid SPI pins (`SCLK=18`, `MOSI=8`, `MISO=10`, `CS=21`, `RST=9`, `INT=17`, `5 MHz`) and static IP configuration
- **THEN** it pulses `RST` low for `50 ms`, waits `500 ms` for W5500 readiness, starts the Ethernet MAC/PHY, configures the static IPv4 address without DHCP, and exposes a valid network interface handle for injection into TCP servers.

#### Scenario: Link state tracking
- **WHEN** the physical Ethernet cable is connected or disconnected
- **THEN** the driver updates its internal link-up status via `ETH_EVENT` / `IP_EVENT` handlers without blocking the real-time control loop on Core 1.
