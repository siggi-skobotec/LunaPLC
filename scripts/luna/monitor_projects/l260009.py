"""L260009 project adapter: fixed decoder/command contract, no UART ownership.
SPDX-License-Identifier: Apache-2.0
"""
import struct
from ..monitor_i18n import ui_message
from ..monitor_protocol import decode_can_recovery

APPLICATION_ID = 0x26000911
PROCESS_ID = 128
TAB = {"id": "l260009", "label": ui_message("l260009_sensors_can"), "page": "/projects/l260009.html"}
POLL_SECONDS = 2.0

def poll_request(index):
    return (PROCESS_ID, 0x04, bytes([index % 4])), (index + 1) % 4
COMMANDS = {
    ("power", True): 0x10,
    ("power", False): 0x11,
    ("dewpoint-override", True): 0x12,
    ("dewpoint-override", False): 0x13,
    # Compatibility aliases for clients using the initial endpoint spelling.
    ("virtual-dewpoint", True): 0x12,
    ("virtual-dewpoint", False): 0x13,
}

class L260009Mixin:
    def _settings(self, payload: bytes) -> None:
        if len(payload) != 26:
            raise ValueError("dewpoint settings length")
        version, flags, temperature, host, sequence, error, writes, failures, maximum = struct.unpack(
            "<BBhIHiIII", payload)
        if version != 1 or flags & ~3 or not 30 <= temperature <= 500:
            raise ValueError("dewpoint settings schema/value")
        item = {"temperature_c": temperature, "persisted": bool(flags & 1),
                "has_result": bool(flags & 2), "host_session_id": host,
                "command_sequence": sequence, "last_error": error,
                "write_attempts": writes, "failures": failures, "maximum_us": maximum,
                "minimum_c": 30, "maximum_c": 500}
        with self.lock:
            self._publish_locked("settings", self.state.get("settings"), item)
            self.state["settings"] = item

    def _sensor(self, payload: bytes) -> None:
        if len(payload) not in (18, 19):
            raise ValueError("sensor length")
        port, status, flags, temperature, oxygen, nox, thermo_age, can_age, accepted = struct.unpack_from("<BBHhhhHHI", payload)
        if port not in range(2, 10):
            raise ValueError("sensor port")
        report = payload[18] if len(payload) == 19 else None
        item = {"port": port, "status": status, "powered": bool(flags & 1),
                "can_communication": bool(flags & 2), "values_valid": bool(flags & 4),
                "temperature_valid": bool(flags & 0x100) if len(payload) == 19 else bool(flags & 4),
                "dewpoint_requested": bool(flags & 8), "dewpoint_condition_met": bool(flags & 16),
                "dewpoint_released": bool(flags & 32), "dewpoint_override": bool(flags & 64),
                "malfunction": bool(flags & 128),
                "temperature_c": temperature / 10 if (flags & (0x100 if len(payload) == 19 else 4)) else None,
                "oxygen_percent": oxygen / 10 if flags & 4 else None,
                "nox_ppm": nox / 10 if flags & 4 else None,
                "thermocouple_age_ms": None if thermo_age == 0xFFFF else thermo_age,
                "can_age_ms": None if can_age == 0xFFFF else can_age,
                "accepted_can_frames": accepted,
                "report_states": None if report is None else {
                    "power": report & 3, "heater_temperature": (report >> 2) & 3,
                    "nox": (report >> 4) & 3, "oxygen": (report >> 6) & 3}}
        item["nox_expected"] = bool(item["temperature_valid"] and
                                    item["thermocouple_age_ms"] is not None and
                                    item["thermocouple_age_ms"] <= 3000)
        item["nox_missing"] = item["nox_expected"] and not item["can_communication"]
        with self.lock:
            self._publish_locked(f"sensors/{port}", self.state["sensors"].get(str(port)), item)
            self.state["sensors"][str(port)] = item

    def _can(self, payload: bytes) -> None:
        if len(payload) not in (20, 56):
            raise ValueError("CAN length")
        bus, state, tx_counter, rx_counter, received, drops, transmitted, errors = struct.unpack_from("<BBBBIIII", payload)
        if bus not in range(4):
            raise ValueError("CAN bus")
        item = {"bus": bus, "state": state, "tx_error_counter": tx_counter,
                "rx_error_counter": rx_counter, "received_frames": received,
                "receive_drops": drops, "transmitted_drw_frames": transmitted,
                "transmit_errors": errors}
        item.update(decode_can_recovery(payload))
        with self.lock:
            self._publish_locked(f"can_buses/{bus}", self.state["can_buses"].get(str(bus)), item)
            self.state["can_buses"][str(bus)] = item
