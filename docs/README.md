# Master Technical Manual: ESP32-S3 Linear Actuator Controller

Welcome to the comprehensive technical documentation suite for the ESP32-S3 Linear Actuator Controller (refactored to a 4-layer Object-Oriented C architecture with Block-Diagram Control Functions and Native USB Modbus RTU).

---

## 📚 Technical Manual Chapters

This documentation suite is organized into 5 dedicated technical chapters:

| Chapter | Document Title | Description & Content Overview |
| :--- | :--- | :--- |
| **Chapter 1** | [System Overview & Physical Kinematics](01_system_overview_and_physics.md) | Problem statement, lead screw geometry, kinematic scale (`0.0424115 mm/pulse`), EMA velocity filter, and wire-by-wire Control Block Diagram (`main/blocos/`). |
| **Chapter 2** | [Hardware Electronics & Electrical Wiring](02_hardware_and_schematics.md) | Complete ESP32-S3 GPIO pinout table, Emergency Stop ISR, Home sensor NC pull-up logic, MCPWM motor driver interface, and I2C LCD wiring. |
| **Chapter 3** | [4-Layer OO-C Architecture & FreeRTOS Concurrency](03_software_architecture_freertos.md) | Strict 4-layer Object-Oriented C design (`HAL` → `Drivers` → `Máquina` → `Aplicação`), Padrão A struct composition & class relationships, Control Block functions, Dual-Core FreeRTOS scheduling (`Core 1` 1000 Hz / 1 ms vs `Core 0` Supervision), ISR + 10 ms E-Stop debounce, and FSM. |
| **Chapter 4** | [Industrial Modbus RTU (USB) Protocol Specification](04_modbus_rtu_and_communication.md) | Native USB Serial JTAG (`115200 8N1`) Modbus RTU slave (`drivers/modbus.h` over `hal/usart.h`), complete 4-table register map, data flow, and Python SCADA supervisory client. |
| **Chapter 5** | [Firmware Build, Bench Validation & Supervisory Tests](05_testing_and_hil_simulation.md) | Pure ESP-IDF v6.0 firmware build pipeline (no `HOST_TEST` firmware conditionals), hardware bench validation checklist, and Python supervisory test suite. |

---

## 🛠️ Quick Start & Build Instructions

### 1. ESP32-S3 Firmware Compilation & Flashing
```bash
source /home/$USER/.espressif/v6.0/esp-idf/export.sh
idf.py build
idf.py -p /dev/ttyACM0 flash
```

### 2. Supervisory SCADA Application (Python / PyQt6)
```bash
./start_supervisory.sh
```
Connect over native USB Serial JTAG (`/dev/ttyACM0`, `115200 8N1`, Slave ID `1`).
