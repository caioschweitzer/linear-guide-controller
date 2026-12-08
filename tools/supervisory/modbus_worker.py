import time
import struct
import queue
import logging
from typing import List, Optional, Tuple, Dict, Any

from PyQt6.QtCore import QThread, pyqtSignal

try:
    from pymodbus.client import ModbusTcpClient
except ImportError:
    from pymodbus.client.sync import ModbusTcpClient  # Fallback for older pymodbus


def registers_to_float(hi: int, lo: int) -> float:
    """Decodes 2 x 16-bit Big-Endian uint16 registers into a 32-bit IEEE 754 float."""
    raw_bytes = struct.pack(">HH", hi & 0xFFFF, lo & 0xFFFF)
    return struct.unpack(">f", raw_bytes)[0]


def float_to_registers(val: float) -> Tuple[int, int]:
    """Encodes a 32-bit IEEE 754 float into 2 x 16-bit Big-Endian uint16 registers."""
    raw_bytes = struct.pack(">f", float(val))
    hi, lo = struct.unpack(">HH", raw_bytes)
    return (hi, lo)


class ModbusWorker(QThread):
    """
    Dedicated QThread worker for executing Modbus TCP socket I/O asynchronously.
    Prevents blocking the PyQt6 GUI main event loop and supports non-blocking auto-reconnect.
    """
    telemetry_updated = pyqtSignal(dict)
    connection_status_changed = pyqtSignal(bool, str)
    log_message = pyqtSignal(str)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.host: str = "192.168.1.100"
        self.port: int = 502
        self.slave_id: int = 1
        self.poll_interval_sec: float = 0.01  # 100Hz polling interval (10ms)
        self.reconnect_interval_sec: float = 2.0  # Retry connection every 2 seconds

        self._running: bool = False
        self._connected: bool = False
        self._user_wants_connected: bool = False
        self._last_reconnect_attempt: float = 0.0
        self._client: Optional[ModbusTcpClient] = None
        self._command_queue: queue.Queue = queue.Queue()
        self._poll_cycle: int = 0
        self._cached_slow_telemetry: Dict[str, Any] = {
            "estop_button": False,
            "start_button": False,
            "safety_enable": False,
            "home_sensor": False,
            "led_status": False,
        }

    def set_connection_params(self, host: str = "192.168.1.100", port: int = 502, slave_id: int = 1):
        self.host = host
        self.port = port
        self.slave_id = slave_id

    def connect_modbus(self):
        """Signals worker thread to initiate connection."""
        self._user_wants_connected = True
        self._command_queue.put({"action": "CONNECT"})

    def disconnect_modbus(self):
        """Signals worker thread to disconnect."""
        self._user_wants_connected = False
        self._command_queue.put({"action": "DISCONNECT"})

    def queue_setpoint(self, setpoint_mm: float):
        self._command_queue.put({"action": "WRITE_SETPOINT", "value": setpoint_mm})

    def queue_command(self, cmd_code: int):
        self._command_queue.put({"action": "WRITE_COMMAND", "value": cmd_code})

    def queue_emergency(self):
        self._command_queue.put({"action": "WRITE_EMERGENCY"})

    def queue_pid_gains(self, kp: float, ki: float, kd: float):
        self._command_queue.put({"action": "WRITE_PID", "kp": kp, "ki": ki, "kd": kd})

    def stop_thread(self):
        self._running = False
        self.disconnect_modbus()
        self.wait(1000)

    def run(self):
        self._running = True
        self.log_message.emit("Modbus TCP worker thread started.")

        while self._running:
            # Process queued action requests first
            self._process_command_queue()

            # Handle automatic reconnection if user activated connection but socket dropped
            now = time.time()
            if self._user_wants_connected and not self._connected:
                if now - self._last_reconnect_attempt >= self.reconnect_interval_sec:
                    self._last_reconnect_attempt = now
                    self._do_connect()

            # Perform routine telemetry polling if connected
            if self._connected and self._client:
                try:
                    telemetry = self._poll_telemetry()
                    if telemetry:
                        self.telemetry_updated.emit(telemetry)
                except Exception as e:
                    self.log_message.emit(f"Error during Modbus TCP polling: {e}")
                    self._handle_disconnect(f"Communication error: {e}")

            time.sleep(self.poll_interval_sec)

        self._cleanup_client()
        self.log_message.emit("Modbus TCP worker thread stopped.")

    def _process_command_queue(self):
        while not self._command_queue.empty():
            try:
                cmd = self._command_queue.get_nowait()
                action = cmd.get("action")

                if action == "CONNECT":
                    self._do_connect()
                elif action == "DISCONNECT":
                    self._do_disconnect()
                elif action == "WRITE_SETPOINT" and self._connected:
                    self._do_write_setpoint(cmd["value"])
                elif action == "WRITE_COMMAND" and self._connected:
                    self._do_write_command(cmd["value"])
                elif action == "WRITE_EMERGENCY" and self._connected:
                    self._do_write_emergency()
                elif action == "WRITE_PID" and self._connected:
                    self._do_write_pid(cmd["kp"], cmd["ki"], cmd["kd"])
            except queue.Empty:
                break
            except Exception as e:
                self.log_message.emit(f"Command execution error ({action}): {e}")

    def _do_connect(self):
        if not self.host:
            self.connection_status_changed.emit(False, "No IP address specified")
            return

        self._cleanup_client()
        self.log_message.emit(f"Connecting to Modbus TCP slave at {self.host}:{self.port} (Slave ID: {self.slave_id})...")

        try:
            self._client = ModbusTcpClient(
                host=self.host,
                port=self.port,
                timeout=1.0,
                retries=1
            )
            connected = self._client.connect()
            if connected:
                self._connected = True
                self.connection_status_changed.emit(True, f"Connected ({self.host}:{self.port})")
                self.log_message.emit(f"Successfully connected to {self.host}:{self.port}.")
            else:
                self._connected = False
                self.connection_status_changed.emit(False, f"Connection failed ({self.host}:{self.port})")
                if self._user_wants_connected:
                    self.log_message.emit(f"TCP connection attempt failed. Will retry in {self.reconnect_interval_sec}s...")
        except Exception as e:
            self._connected = False
            self.connection_status_changed.emit(False, f"Connection error: {e}")
            if self._user_wants_connected:
                self.log_message.emit(f"Exception connecting to {self.host}:{self.port}: {e}. Retrying...")

    def _do_disconnect(self):
        if self._connected or self._client:
            self._cleanup_client()
            self._connected = False
            self.connection_status_changed.emit(False, "Disconnected")
            self.log_message.emit("Disconnected from Modbus TCP server.")

    def _handle_disconnect(self, reason: str):
        self._cleanup_client()
        self._connected = False
        self.connection_status_changed.emit(False, reason)
        if self._user_wants_connected:
            self.log_message.emit(f"Connection lost ({reason}). Auto-reconnect active, retrying in {self.reconnect_interval_sec}s...")

    def _cleanup_client(self):
        if self._client:
            try:
                self._client.close()
            except Exception:
                pass
            self._client = None

    def _do_write_setpoint(self, val_mm: float):
        hi, lo = float_to_registers(val_mm)
        res = self._client.write_registers(address=0x0000, values=[hi, lo], slave=self.slave_id)
        if hasattr(res, "isError") and res.isError():
            self.log_message.emit(f"Failed to write setpoint {val_mm:.2f} mm")
        else:
            self.log_message.emit(f"Set Target Position -> {val_mm:.2f} mm")

    def _do_write_command(self, cmd_code: int):
        cmd_names = {1: "START", 2: "STOP", 3: "RESET", 4: "HOME", 99: "SIMULATE_EMERGENCY"}
        name = cmd_names.get(cmd_code, f"CMD_{cmd_code}")
        res = self._client.write_register(address=0x0002, value=cmd_code, slave=self.slave_id)
        if hasattr(res, "isError") and res.isError():
            self.log_message.emit(f"Failed to write command {name}")
        else:
            self.log_message.emit(f"Sent Command -> {name} ({cmd_code})")

    def _do_write_emergency(self):
        # Write command 99 (SIMULATE_EMERGENCY) to Holding Reg 0x0002
        self._do_write_command(99)
        # Also set Remote Emergency Coil (Coil Bit 1)
        try:
            self._client.write_coil(address=0x0001, value=True, slave=self.slave_id)
            self.log_message.emit("Triggered Remote Emergency Stop Coil (Coil 1).")
        except Exception as e:
            self.log_message.emit(f"Emergency coil trigger warning: {e}")

    def _do_write_pid(self, kp: float, ki: float, kd: float):
        kp_hi, kp_lo = float_to_registers(kp)
        ki_hi, ki_lo = float_to_registers(ki)
        kd_hi, kd_lo = float_to_registers(kd)
        payload = [kp_hi, kp_lo, ki_hi, ki_lo, kd_hi, kd_lo]

        res = self._client.write_registers(address=0x0003, values=payload, slave=self.slave_id)
        if hasattr(res, "isError") and res.isError():
            self.log_message.emit("Failed to update PID gains via Modbus.")
        else:
            self.log_message.emit(f"Updated PID Gains -> Kp: {kp:.6f}, Ki: {ki:.6f}, Kd: {kd:.6f}")

    def _poll_telemetry(self) -> Optional[Dict[str, Any]]:
        if not self._client or not self._connected:
            return None

        # 1. Read Input Registers 0x0000 to 0x0006 (7 registers: Pos, Vel, Duty, State)
        res_in = self._client.read_input_registers(address=0x0000, count=7, slave=self.slave_id)
        if hasattr(res_in, "isError") and res_in.isError():
            return None

        pos = registers_to_float(res_in.registers[0], res_in.registers[1])
        vel = registers_to_float(res_in.registers[2], res_in.registers[3])
        duty = registers_to_float(res_in.registers[4], res_in.registers[5])
        state = res_in.registers[6]

        # 2. Read Holding Registers 0x0000 to 0x0008 (9 registers: setpoint, command, kp, ki, kd)
        res_hold = self._client.read_holding_registers(address=0x0000, count=9, slave=self.slave_id)
        setpoint = 0.0
        kp, ki, kd = 2.0, 0.5, 0.05
        if not (hasattr(res_hold, "isError") and res_hold.isError()):
            setpoint = registers_to_float(res_hold.registers[0], res_hold.registers[1])
            kp = registers_to_float(res_hold.registers[3], res_hold.registers[4])
            ki = registers_to_float(res_hold.registers[5], res_hold.registers[6])
            kd = registers_to_float(res_hold.registers[7], res_hold.registers[8])

        # 3 & 4. Read Discrete Inputs and Coils every 5 cycles (~20 Hz)
        if (self._poll_cycle % 5) == 0:
            res_disc = self._client.read_discrete_inputs(address=0x0000, count=4, slave=self.slave_id)
            if not (hasattr(res_disc, "isError") and res_disc.isError()):
                bits = res_disc.bits
                self._cached_slow_telemetry["estop_button"] = bits[0] if len(bits) > 0 else False
                self._cached_slow_telemetry["start_button"] = bits[1] if len(bits) > 1 else False
                self._cached_slow_telemetry["safety_enable"] = bits[2] if len(bits) > 2 else False
                self._cached_slow_telemetry["home_sensor"] = bits[3] if len(bits) > 3 else False

            res_coils = self._client.read_coils(address=0x0000, count=1, slave=self.slave_id)
            if not (hasattr(res_coils, "isError") and res_coils.isError()):
                self._cached_slow_telemetry["led_status"] = res_coils.bits[0] if len(res_coils.bits) > 0 else False

        self._poll_cycle += 1

        return {
            "timestamp": time.time(),
            "target_setpoint": setpoint,
            "current_position": pos,
            "current_velocity": vel,
            "duty_cycle": duty,
            "machine_state": state,
            "estop_button": self._cached_slow_telemetry["estop_button"],
            "start_button": self._cached_slow_telemetry["start_button"],
            "safety_enable": self._cached_slow_telemetry["safety_enable"],
            "home_sensor": self._cached_slow_telemetry["home_sensor"],
            "led_status": self._cached_slow_telemetry["led_status"],
            "kp": kp,
            "ki": ki,
            "kd": kd,
        }
