# Chapter 5: Firmware Build, Bench Validation & Supervisory Tests

## 1. Pure Embedded ESP-IDF Firmware Build

Following the 4-layer Object-Oriented C refactoring (`layered-oo-c-refactor`), **all `#ifdef HOST_TEST` simulation conditionals and host mock stubs were removed from `main/`**. The firmware targets the ESP32-S3 directly using ESP-IDF v6.0.

### 1.1 Build & Flash Commands
```bash
source /home/$USER/.espressif/v6.0/esp-idf/export.sh
idf.py build
idf.py -p /dev/ttyACM0 flash
```

### 1.2 Registered Firmware Modules (`main/CMakeLists.txt`)
- **HAL (`main/hal/`)**: `dio.c`, `pwm.c`, `pcnt.c`, `timer.c`, `i2c.c`, `usart.c`
- **Drivers (`main/drivers/`)**: `motor.c`, `encoder.c`, `botao.c`, `led.c`, `display.c`, `modbus.c`
- **Control Blocks (`main/blocos/`)**: `control_blocks.c`
- **Máquina (`main/maquina/`)**: `servo_motor.c`, `guia_linear.c`
- **Aplicação (`main/app/`)**: `app_controller.c`, `main.c`

---

## 2. Hardware Bench Validation Checklist

After flashing `build/controlador_guia_linear.bin` onto the ESP32-S3:

1. **USB Modbus RTU Connectivity**: Launch `./start_supervisory.sh`, select `/dev/ttyACM0` (`115200 8N1`, Slave ID `1`), and verify continuous telemetry polling (`pos_mm`, `vel_mm_s`, `duty_pct`, `state = IDLE`).
2. **Discrete Inputs & Panel Buttons**:
   - Press physical `Start` (`GPIO 11`) → verify Discrete Input bit `1` toggles and state transitions `IDLE ↔ MOVING`.
   - Press physical `Emergency` (`GPIO 12`) → verify immediate brake, state `EMERGENCY`, 5 Hz LED blink, and `START` rejection until released + `CMD_RESET`.
   - Actuate `Home Sensor` (`GPIO 37`) → verify Discrete Input bit `3` turns `1`.
3. **Autonomous Homing (`MB_CMD_HOME = 4`)**: Verify carriage moves at `-60%` effort until Home triggers, brakes immediately, zeroes position to `0.00 mm`, and returns to `IDLE`.
4. **Closed-Loop Positioning (`MB_CMD_START = 1`)**: Send setpoint within `[0.0, 670.0] mm`, verify smooth convergence via the Control Block Diagram (`control_blocks.c`) and zero effort inside `±0.05 mm` deadband.
5. **Open-Loop Identification (`MB_CMD_OPEN_LOOP_TEST = 5`)**:
   - **Brake Mode (`0`)**: Verify stop at `536.0 mm` (80% travel) and burst download (`BURST_STATUS_READY`).
   - **Coast Mode (`1`)**: Verify effort cuts to `0.0%` at `open_loop_coast_pos_mm` and continues recording until natural stop (`|vel| <= 2.0 mm/s` for `0.15 s`).
6. **I2C LCD Display**: Verify 2 Hz refresh (`P:xxx.xx mm`, `V:xxx.x S:STATE`) and automatic recovery after disconnecting/reconnecting the I2C bus.

---

## 3. Python Supervisory Test Suite

The Python supervisory UI and multi-curve analysis tests (`tests/test_supervisory_ui.py`, `tests/test_open_loop_multi_curve.py`) do not depend on `HOST_TEST` C compilation and can be executed directly with `pytest`:

```bash
PYTHONPATH=. tests/.venv/bin/pytest tests/test_supervisory_ui.py tests/test_open_loop_multi_curve.py -v
```
