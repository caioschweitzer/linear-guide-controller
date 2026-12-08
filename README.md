## Quick Start & Build Instructions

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
