#!/usr/bin/env python3
"""Active Luna Monitor UART functional/load/stability test.

Requires pyserial. The result is printed as JSON so a hardware run can be
archived without parsing terminal presentation.
"""

from __future__ import annotations

import argparse
import collections
import json
import random
import struct
import sys
import time
from pathlib import Path
from typing import Optional

try:
    from .monitor_protocol import Frame, MAGIC, crc16, encode, decode_pit, decode_panic, decode_can_recovery
except ImportError:  # Direct execution from scripts/luna.
    from monitor_protocol import Frame, MAGIC, crc16, encode, decode_pit, decode_panic, decode_can_recovery

CORE, HEALTH, RUNTIME, LOGGING, L260009 = 0x00, 0x01, 0x02, 0x03, 0x80


class Parser:
    def __init__(self) -> None:
        self.buffer = bytearray()
        self.crc_errors = 0
        self.oversize = 0
        self.raw_bytes = 0
        self.raw_tail = bytearray()

    def discard_raw(self, data: bytes) -> None:
        self.raw_bytes += len(data)
        self.raw_tail.extend(data)
        if len(self.raw_tail) > 32768:
            del self.raw_tail[:-32768]

    def feed(self, data: bytes) -> list[Frame]:
        self.buffer.extend(data)
        result: list[Frame] = []
        while True:
            start = self.buffer.find(MAGIC)
            if start < 0:
                keep = 1 if self.buffer.endswith(MAGIC[:1]) else 0
                self.discard_raw(bytes(self.buffer[:-keep] if keep else self.buffer))
                if keep:
                    del self.buffer[:-1]
                else:
                    self.buffer.clear()
                break
            if start:
                self.discard_raw(bytes(self.buffer[:start]))
                del self.buffer[:start]
            if len(self.buffer) < 8:
                break
            process, sub_id, sequence, size = struct.unpack_from("<BBHH", self.buffer, 2)
            if size > 512:
                self.oversize += 1
                del self.buffer[0]
                continue
            total = 10 + size
            if len(self.buffer) < total:
                break
            candidate = bytes(self.buffer[:total])
            expected = struct.unpack_from("<H", candidate, total - 2)[0]
            if crc16(candidate[2:-2]) != expected:
                self.crc_errors += 1
                del self.buffer[0]
                continue
            result.append(Frame(process, sub_id, sequence, candidate[8:-2]))
            del self.buffer[:total]
        return result


class Run:
    def __init__(self, serial_port, mode: str, duration: float, request_rate: float,
                 fixed_view: Optional[int], probes: bool,
                 manual_off_ports: list[int], activate_ports: list[int]) -> None:
        self.serial = serial_port
        self.mode = mode
        self.duration = duration
        self.request_rate = request_rate
        self.fixed_view = fixed_view
        self.probes = probes
        self.manual_off_ports = manual_off_ports
        self.activate_ports = activate_ports
        self.parser = Parser()
        self.host_session = random.SystemRandom().randrange(1, 2**32)
        self.sequence = random.SystemRandom().randrange(0, 2**16)
        self.counts: collections.Counter[str] = collections.Counter()
        self.last_target_sequence: Optional[int] = None
        self.target_sessions: list[int] = []
        self.last_target_uptime_ms: Optional[int] = None
        self.heartbeats: list[dict] = []
        self.health: list[dict] = []
        self.runtime: list[dict] = []
        self.entries: dict[str, dict] = {}
        self.monitor_services: dict[str, dict] = {}
        self.interrupts: dict[str, dict] = {}
        self.sensors: dict[int, dict] = {}
        self.can_buses: dict[int, dict] = {}
        self.sensor_first_frames: dict[int, int] = {}
        self.logs: list[str] = []
        self.panics: list[dict] = []
        self.timing_events: list[dict] = []
        self.previous_timing: dict[str, int] = {}
        self.run_start = time.monotonic()
        self.active_process = L260009

    def send(self, process: int, sub_id: int, payload: bytes = b"", fragmented: bool = False) -> int:
        sequence = self.sequence
        self.sequence = (self.sequence + 1) & 0xFFFF
        raw = encode(process, sub_id, sequence, payload)
        if fragmented:
            for end in (1, 3, 7, len(raw)):
                begin = 0 if end == 1 else (1 if end == 3 else (3 if end == 7 else 7))
                self.serial.write(raw[begin:end])
                self.serial.flush()
                time.sleep(0.012)
        else:
            self.serial.write(raw)
        self.counts["tx_frames"] += 1
        self.counts["tx_bytes"] += len(raw)
        return sequence

    def heartbeat(self, process: int) -> None:
        self.active_process = process
        self.send(CORE, 0x08, struct.pack("<IBBB", self.host_session, 0, process, 0))

    def receive(self) -> None:
        waiting = self.serial.in_waiting
        data = self.serial.read(waiting if waiting else 1)
        if not data:
            return
        self.counts["rx_bytes"] += len(data)
        for frame in self.parser.feed(data):
            self.accept(frame)

    def accept(self, frame: Frame) -> None:
        if frame.process == CORE and frame.sub_id == 0x0A:
            self.panics.append(decode_panic(frame.payload))
            return
        self.counts["rx_frames"] += 1
        self.counts[f"rx_{frame.process:02x}_{frame.sub_id:02x}"] += 1
        if self.last_target_sequence is not None:
            delta = (frame.sequence - self.last_target_sequence) & 0xFFFF
            if delta == 0:
                self.counts["target_sequence_duplicates"] += 1
            elif delta > 32767:
                self.counts["target_sequence_reordered"] += 1
            elif delta > 1:
                self.counts["target_sequence_gaps"] += delta - 1
        self.last_target_sequence = frame.sequence
        try:
            if frame.process == CORE and frame.sub_id == 0x01:
                self.decode_heartbeat(frame.payload)
            elif frame.process == HEALTH and frame.sub_id == 0x01:
                self.decode_health(frame.payload)
            elif frame.process == RUNTIME and frame.sub_id == 0x01:
                self.decode_runtime(frame.payload)
            elif frame.process == RUNTIME and frame.sub_id == 0x04:
                self.decode_entry(frame.payload)
            elif frame.process == RUNTIME and frame.sub_id == 0x08:
                self.decode_monitor_service(frame.payload)
            elif frame.process == RUNTIME and frame.sub_id == 0x06:
                self.decode_interrupt(frame.payload)
            elif frame.process == L260009 and frame.sub_id == 0x01:
                self.decode_sensor(frame.payload)
            elif frame.process == L260009 and frame.sub_id == 0x03:
                self.decode_can_bus(frame.payload)
            elif frame.process == LOGGING and frame.sub_id == 0x01 and len(frame.payload) >= 4:
                self.logs.append(frame.payload[4:].decode("utf-8", "replace"))
                self.logs = self.logs[-200:]
        except (struct.error, ValueError):
            self.counts["decode_errors"] += 1

    def decode_heartbeat(self, payload: bytes) -> None:
        if len(payload) != 44:
            raise ValueError("heartbeat length")
        fields = struct.unpack("<BBBIIQHHIIIHIHB", payload)
        item = {"version": list(fields[0:3]), "application_id": fields[3],
                "session_id": fields[4], "uptime_ms": fields[5],
                "cpu_average_permille": fields[6], "cpu_peak_permille": fields[7],
                "ram_free": fields[8], "ram_total": fields[9], "missed_ticks": fields[10],
                "flags": fields[11], "last_error": fields[12],
                "restart_count": fields[13], "process_count": fields[14]}
        rebooted = (self.last_target_uptime_ms is not None and
                    item["uptime_ms"] < self.last_target_uptime_ms)
        session_changed = bool(self.target_sessions) and \
            self.target_sessions[-1] != item["session_id"]
        if not self.target_sessions or session_changed or rebooted:
            if self.target_sessions:
                self.timing_events.append({
                    "observed_at_s": round(time.monotonic() - self.run_start, 6),
                    "uptime_ms": item["uptime_ms"], "counter": "target_restart",
                    "previous_session_id": self.target_sessions[-1],
                    "session_id": item["session_id"],
                    "session_id_changed": session_changed,
                })
                self.can_buses.clear()
            self.target_sessions.append(item["session_id"])
        self.last_target_uptime_ms = item["uptime_ms"]
        self.heartbeats.append(item)
        self.heartbeats = self.heartbeats[-10:]

    def decode_health(self, payload: bytes) -> None:
        if len(payload) not in (95, 124, 132, 160):
            raise ValueError("health length")
        item = {"request_sequence": struct.unpack_from("<H", payload, 0)[0],
                "uptime_ms": struct.unpack_from("<Q", payload, 2)[0],
                "cpu_average_permille": struct.unpack_from("<H", payload, 10)[0],
                "cpu_peak_permille": struct.unpack_from("<H", payload, 12)[0],
                "scheduler_average_permille": struct.unpack_from("<H", payload, 14)[0],
                "scheduler_peak_permille": struct.unpack_from("<H", payload, 16)[0],
                "missed_ticks": struct.unpack_from("<I", payload, 18)[0],
                "budget_overruns": struct.unpack_from("<I", payload, 22)[0],
                "memory_valid": payload[26], "ram_free": struct.unpack_from("<I", payload, 27)[0],
                "ram_total": struct.unpack_from("<I", payload, 31)[0],
                "crc_errors": struct.unpack_from("<I", payload, 35)[0],
                "oversize_frames": struct.unpack_from("<I", payload, 39)[0],
                "parser_timeouts": struct.unpack_from("<I", payload, 43)[0],
                "unknown_process": struct.unpack_from("<I", payload, 47)[0],
                "tx_busy": struct.unpack_from("<I", payload, 51)[0],
                "tx_no_space": struct.unpack_from("<I", payload, 55)[0],
                "uart_rx_overruns": struct.unpack_from("<I", payload, 59)[0],
                "uart_rx_high_watermark": struct.unpack_from("<I", payload, 63)[0],
                "uart_tx_bytes": struct.unpack_from("<I", payload, 67)[0],
                "uart_tx_high_watermark": struct.unpack_from("<I", payload, 71)[0],
                "uart_tx_producer_busy": struct.unpack_from("<I", payload, 75)[0],
                "uart_tx_no_space": struct.unpack_from("<I", payload, 79)[0],
                "uart_irq_budget_exhaustions": struct.unpack_from("<I", payload, 83)[0],
                "log_published": struct.unpack_from("<I", payload, 87)[0],
                "log_dropped": struct.unpack_from("<I", payload, 91)[0]}
        if len(payload) >= 124:
            item.update({
                "dropped_fast_run": struct.unpack_from("<I", payload, 95)[0],
                "maximum_fast_run_gap_ticks": struct.unpack_from("<I", payload, 99)[0],
                "phase_budget_overruns": struct.unpack_from("<I", payload, 103)[0],
                "reserve_uses": struct.unpack_from("<I", payload, 107)[0],
                "extended_main_cycles": struct.unpack_from("<I", payload, 111)[0],
                "dropped_main_frames": struct.unpack_from("<I", payload, 115)[0],
                "main_recovery_frames_remaining": struct.unpack_from("<I", payload, 119)[0],
                "main_recovery_active": bool(payload[123]),
            })
        if len(payload) >= 132:
            item.update({
                "third_main_frame_tasks": struct.unpack_from("<I", payload, 124)[0],
                "fourth_main_frame_tasks": struct.unpack_from("<I", payload, 128)[0],
            })
        if len(payload) >= 160:
            item.update(decode_pit(payload))
        for name in ("budget_overruns", "dropped_fast_run", "phase_budget_overruns",
                     "reserve_uses", "extended_main_cycles", "dropped_main_frames",
                     "third_main_frame_tasks", "fourth_main_frame_tasks",
                     "pit_service_gaps", "pit_overruns"):
            if name not in item:
                continue
            previous = self.previous_timing.get(name, item[name])
            if item[name] > previous:
                self.timing_events.append({"observed_at_s": round(time.monotonic() - self.run_start, 6),
                                           "uptime_ms": item["uptime_ms"], "counter": name,
                                           "delta": item[name] - previous, "value": item[name]})
            self.previous_timing[name] = item[name]
        self.health.append(item)

    def decode_runtime(self, payload: bytes) -> None:
        if len(payload) not in (45, 74, 82):
            raise ValueError("runtime length")
        item = {"request_sequence": struct.unpack_from("<H", payload, 0)[0], "valid": payload[2],
                "frequency_hz": struct.unpack_from("<I", payload, 3)[0],
                "cpu_average_permille": struct.unpack_from("<H", payload, 7)[0],
                "cpu_peak_permille": struct.unpack_from("<H", payload, 9)[0],
                "scheduler_average_permille": struct.unpack_from("<H", payload, 11)[0],
                "scheduler_peak_permille": struct.unpack_from("<H", payload, 13)[0],
                "tick_jitter_max_cycles": struct.unpack_from("<I", payload, 15)[0],
                "scheduler_wake_max_cycles": struct.unpack_from("<I", payload, 19)[0],
                "missed_ticks": struct.unpack_from("<I", payload, 23)[0],
                "budget_overruns": struct.unpack_from("<I", payload, 27)[0],
                "last_overrun_task_id": struct.unpack_from("<H", payload, 31)[0],
                "last_overrun_callback_id": struct.unpack_from("<I", payload, 33)[0],
                "last_overrun_cycles": struct.unpack_from("<I", payload, 37)[0],
                "entry_count": struct.unpack_from("<H", payload, 41)[0],
                "trace_count": struct.unpack_from("<H", payload, 43)[0]}
        if len(payload) >= 74:
            item.update({
                "dropped_fast_run": struct.unpack_from("<I", payload, 45)[0],
                "maximum_fast_run_gap_ticks": struct.unpack_from("<I", payload, 49)[0],
                "phase_budget_overruns": struct.unpack_from("<I", payload, 53)[0],
                "reserve_uses": struct.unpack_from("<I", payload, 57)[0],
                "extended_main_cycles": struct.unpack_from("<I", payload, 61)[0],
                "dropped_main_frames": struct.unpack_from("<I", payload, 65)[0],
                "main_recovery_frames_remaining": struct.unpack_from("<I", payload, 69)[0],
                "main_recovery_active": bool(payload[73]),
            })
        if len(payload) >= 82:
            item.update({
                "third_main_frame_tasks": struct.unpack_from("<I", payload, 74)[0],
                "fourth_main_frame_tasks": struct.unpack_from("<I", payload, 78)[0],
            })
        frequency = item["frequency_hz"]
        item["tick_jitter_max_us"] = ((item["tick_jitter_max_cycles"] * 1_000_000 +
                                       frequency - 1) // frequency if frequency else None)
        item["scheduler_wake_max_us"] = ((item["scheduler_wake_max_cycles"] * 1_000_000 +
                                          frequency - 1) // frequency if frequency else None)
        item["last_overrun_us"] = (item["last_overrun_cycles"] * 1_000_000 +
                                    frequency - 1) // frequency if frequency else None
        if self.timing_events and self.timing_events[-1]["counter"] == "budget_overruns" and \
                self.timing_events[-1]["value"] == item["budget_overruns"]:
            self.timing_events[-1].update({
                "task_id": item["last_overrun_task_id"],
                "callback_id": item["last_overrun_callback_id"],
                "duration_us": item["last_overrun_us"],
            })
        self.runtime.append(item)

    def decode_entry(self, payload: bytes) -> None:
        if len(payload) != 35:
            raise ValueError("entry length")
        task_id = struct.unpack_from("<H", payload, 4)[0]
        callback = struct.unpack_from("<I", payload, 6)[0]
        item = {"index": struct.unpack_from("<H", payload, 2)[0], "task_id": task_id,
                "callback_id": callback, "queue": payload[10],
                "average_us": struct.unpack_from("<I", payload, 11)[0],
                "maximum_us": struct.unpack_from("<I", payload, 15)[0],
                "total_cycles": struct.unpack_from("<I", payload, 19)[0],
                "invocations": struct.unpack_from("<I", payload, 23)[0],
                "window_overruns": struct.unpack_from("<I", payload, 27)[0],
                "lifetime_overruns": struct.unpack_from("<I", payload, 31)[0]}
        self.entries[f"{task_id:04x}:{callback}"] = item

    def decode_monitor_service(self, payload: bytes) -> None:
        if len(payload) != 14:
            raise ValueError("monitor service length")
        item = {"index": struct.unpack_from("<H", payload, 2)[0], "process": payload[4],
                "received_frames": struct.unpack_from("<I", payload, 5)[0],
                "maximum_dispatch_us": struct.unpack_from("<I", payload, 9)[0],
                "maximum_dispatch_sub_id": payload[13]}
        self.monitor_services[str(item["process"])] = item

    def decode_interrupt(self, payload: bytes) -> None:
        if len(payload) != 22:
            raise ValueError("interrupt length")
        index, vector = struct.unpack_from("<HH", payload, 2)
        count, total_cycles, maximum_cycles, frequency = struct.unpack_from("<IIII", payload, 6)
        self.interrupts[str(vector)] = {
            "index": index, "vector": vector, "external_irq": vector - 16,
            "count": count, "total_cycles": total_cycles,
            "maximum_cycles": maximum_cycles, "frequency_hz": frequency,
            "maximum_us": ((maximum_cycles * 1_000_000 + frequency - 1) // frequency
                           if frequency else None),
        }

    def decode_sensor(self, payload: bytes) -> None:
        if len(payload) not in (18, 19):
            raise ValueError("sensor length")
        port, state, flags, temperature, oxygen, nox, thermo_age, can_age, accepted = struct.unpack_from(
            "<BBHhhhHHI", payload)
        if port not in self.sensor_first_frames:
            self.sensor_first_frames[port] = accepted
        report = payload[18] if len(payload) == 19 else None
        self.sensors[port] = {"state": state, "flags": flags, "powered": bool(flags & 1),
                              "communication": bool(flags & 2), "values_valid": bool(flags & 4),
                              "temperature_valid": bool(flags & 0x100) if report is not None else bool(flags & 4),
                              "temperature_c": temperature / 10, "oxygen_percent": oxygen / 10,
                              "nox_ppm": nox / 10, "thermocouple_age_ms": thermo_age,
                              "can_age_ms": can_age, "accepted_can_frames": accepted,
                              "accepted_frame_growth": accepted - self.sensor_first_frames[port],
                              "report_status_bits": report}

    def decode_can_bus(self, payload: bytes) -> None:
        if len(payload) not in (20, 56):
            raise ValueError("CAN bus length")
        bus, state, tx_error_counter, rx_error_counter, received, drops, transmitted, errors = \
            struct.unpack_from("<BBBBIIII", payload)
        first_received = self.can_buses.get(bus, {}).get("first_received_frames", received)
        self.can_buses[bus] = {"state": state, "transmit_error_counter": tx_error_counter,
                               "receive_error_counter": rx_error_counter,
                               "received_frames": received, "receive_drops": drops,
                               "transmitted_drw_frames": transmitted,
                               "transmit_errors": errors,
                               "first_received_frames": first_received,
                               "received_frame_growth": received - first_received}
        self.can_buses[bus].update(decode_can_recovery(payload))

    def initial_probes(self) -> None:
        self.serial.reset_input_buffer()
        self.send(CORE, 0x02)
        self.send(CORE, 0x04, fragmented=True)
        self.send(HEALTH, 0x02)
        self.send(RUNTIME, 0x02)
        for index in range(16):
            self.send(RUNTIME, 0x03, struct.pack("<H", index))
        for index in range(8):
            self.send(RUNTIME, 0x07, struct.pack("<H", index))
        self.send(RUNTIME, 0x05, struct.pack("<H", 0))
        for port in range(2, 10):
            self.send(L260009, 0x02, bytes([port]))
        for bus in range(4):
            self.send(L260009, 0x04, bytes([bus]))
        self.send(L260009, 0x10, b"\x09")
        self.send(L260009, 0x02, b"\x09")
        self.send(L260009, 0x11, b"\x09")
        self.send(L260009, 0x12, b"\x09")
        self.send(L260009, 0x13, b"\x09")
        self.send(L260009, 0xFE, b"\x04")
        self.send(0x70, 1)
        damaged = bytearray(encode(L260009, 0x02, self.sequence, b"\x02"))
        self.sequence = (self.sequence + 1) & 0xFFFF
        damaged[-1] ^= 0x80
        self.serial.write(b"garbage" + damaged + b"\xA5\x00\x5A")
        self.counts["tx_invalid_frames"] += 1

    def run(self) -> dict:
        start = time.monotonic()
        self.run_start = start
        initial_view = L260009 if self.fixed_view is None else self.fixed_view
        self.heartbeat(initial_view)
        for port in self.manual_off_ports:
            self.send(L260009, 0x11, bytes([port]))
        for port in self.activate_ports:
            self.send(L260009, 0x10, bytes([port]))
        if self.probes:
            self.initial_probes()
        next_heartbeat = start + 0.5
        next_progress = start + 30.0
        next_request = start
        next_view = start + (10.0 if self.mode == "smoke" else 30.0)
        request_index = 0
        views = [L260009, RUNTIME, HEALTH]
        view_index = 0
        while time.monotonic() - start < self.duration:
            now = time.monotonic()
            self.receive()
            if now >= next_progress:
                latest = self.health[-1] if self.health else {}
                print(json.dumps({"elapsed_s": round(now - start, 1),
                    "health_samples": len(self.health), "panics": len(self.panics),
                    "sessions": len(self.target_sessions),
                    **{key: latest.get(key) for key in ("uptime_ms", "cpu_average_permille",
                        "dropped_fast_run", "dropped_main_frames", "pit_max_us",
                        "pit_max_gap_us", "pit_service_gaps", "pit_overruns")}}),
                    file=sys.stderr, flush=True)
                next_progress = now + 30.0
            if now >= next_heartbeat:
                self.heartbeat(views[view_index] if self.fixed_view is None
                               else self.fixed_view)
                next_heartbeat += 1.0
            if self.fixed_view is None and now >= next_view:
                view_index = (view_index + 1) % len(views)
                self.heartbeat(views[view_index])
                next_view += 10.0 if self.mode == "smoke" else 30.0
            if self.request_rate > 0 and now >= next_request:
                if request_index % 6 == 0:
                    self.send(L260009, 0x02, bytes([2 + (request_index // 6) % 8]))
                elif request_index % 6 == 1:
                    self.send(L260009, 0x04, bytes([(request_index // 6) % 4]))
                elif request_index % 6 == 2:
                    self.send(RUNTIME, 0x02)
                elif request_index % 6 == 3:
                    self.send(HEALTH, 0x02)
                elif request_index % 6 == 4:
                    self.send(RUNTIME, 0x07, struct.pack("<H", (request_index // 6) % 5))
                else:
                    self.send(RUNTIME, 0x05, struct.pack("<H", (request_index // 6) % 64))
                request_index += 1
                next_request += 1.0 / self.request_rate
            time.sleep(0.002)
        drain_until = time.monotonic() + 0.5
        while time.monotonic() < drain_until:
            self.receive()
        actual_duration_s = time.monotonic() - start
        third_first = self.health[0].get("third_main_frame_tasks") if self.health else None
        third_last = self.health[-1].get("third_main_frame_tasks") if self.health else None
        fourth_first = self.health[0].get("fourth_main_frame_tasks") if self.health else None
        fourth_last = self.health[-1].get("fourth_main_frame_tasks") if self.health else None
        third_delta = (sum(event.get("delta", 0) for event in self.timing_events
                           if event["counter"] == "third_main_frame_tasks")
                       if third_first is not None and third_last is not None else None)
        fourth_delta = (sum(event.get("delta", 0) for event in self.timing_events
                            if event["counter"] == "fourth_main_frame_tasks")
                        if fourth_first is not None and fourth_last is not None else None)
        result = {"mode": self.mode, "requested_duration_s": self.duration,
                  "actual_duration_s": round(actual_duration_s, 3),
                  "fixed_view": self.fixed_view, "initial_probes": self.probes,
                  "manual_off_ports": self.manual_off_ports,
                  "activate_ports": self.activate_ports,
                  "host_session_id": self.host_session, "counts": dict(self.counts),
                  "host_parser": {"crc_errors": self.parser.crc_errors,
                                  "oversize": self.parser.oversize,
                                  "raw_bytes": self.parser.raw_bytes,
                                  "raw_tail": self.parser.raw_tail.decode("utf-8", "replace")},
                  "target_sessions": self.target_sessions,
                  "last_heartbeat": self.heartbeats[-1] if self.heartbeats else None,
                  "first_health": self.health[0] if self.health else None,
                  "last_health": self.health[-1] if self.health else None,
                  "last_runtime": self.runtime[-1] if self.runtime else None,
                  "timing_events": self.timing_events,
                  "panics": self.panics,
                  "health_samples": self.health,
                  "timing_statistics": {
                      "health_samples": len(self.health),
                      "cpu_average_permille_mean": (round(sum(v["cpu_average_permille"] for v in self.health) / len(self.health), 3) if self.health else None),
                      "cpu_peak_permille_max": (max(v["cpu_peak_permille"] for v in self.health) if self.health else None),
                      "scheduler_average_permille_mean": (round(sum(v["scheduler_average_permille"] for v in self.health) / len(self.health), 3) if self.health else None),
                      "scheduler_peak_permille_max": (max(v["scheduler_peak_permille"] for v in self.health) if self.health else None),
                      "third_main_frame_tasks_first": third_first,
                      "third_main_frame_tasks_last": third_last,
                      "third_main_frame_tasks_delta": third_delta,
                      "third_main_frame_tasks_per_minute": (round(third_delta * 60.0 / actual_duration_s, 6) if third_delta is not None and actual_duration_s > 0 else None),
                      "fourth_main_frame_tasks_first": fourth_first,
                      "fourth_main_frame_tasks_last": fourth_last,
                      "fourth_main_frame_tasks_delta": fourth_delta,
                      "fourth_main_frame_tasks_per_minute": (round(fourth_delta * 60.0 / actual_duration_s, 6) if fourth_delta is not None and actual_duration_s > 0 else None),
                  },
                  "scheduler_entries": self.entries,
                  "interrupts": self.interrupts,
                  "monitor_services": self.monitor_services,
                  "sensors": self.sensors, "can_buses": self.can_buses, "logs": self.logs}
        result["checks"] = {
            "single_target_session": len(self.target_sessions) == 1,
            "no_fatal": not self.panics and bool(self.heartbeats) and
                        (self.heartbeats[-1]["last_error"] & 0xF) not in (4, 5),
            "no_missed_ticks": bool(self.health) and self.health[-1]["missed_ticks"] == 0,
            "no_budget_overruns": bool(self.health) and self.health[-1]["budget_overruns"] == 0,
            "no_uart_rx_overruns": bool(self.health) and self.health[-1]["uart_rx_overruns"] == 0,
            "four_communicating_sensors": sum(1 for value in self.sensors.values()
                                                if value["communication"]) >= 4,
            "four_growing_sensor_streams": sum(1 for value in self.sensors.values()
                                              if value["accepted_frame_growth"] > 0) >= 4,
            "all_can_buses_observed": len(self.can_buses) == 4,
            "no_can_queue_drops": len(self.can_buses) == 4 and
                                  all(value["receive_drops"] == 0 for value in self.can_buses.values()),
            "no_can_transmit_errors": len(self.can_buses) == 4 and
                                      all(value["transmit_errors"] == 0 for value in self.can_buses.values()),
        }
        return result


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("port")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--mode", choices=("smoke", "load", "stability"), default="smoke")
    parser.add_argument("--duration", type=float)
    parser.add_argument("--request-rate", type=float)
    parser.add_argument("--fixed-view",
                        choices=("rotating", "none", "l260009", "runtime", "health"),
                        default="rotating")
    parser.add_argument("--no-probes", action="store_true")
    parser.add_argument("--manual-off-port", action="append", type=int, default=[])
    parser.add_argument("--activate-port", action="append", type=int, default=[])
    parser.add_argument("--output", type=Path,
                        help="also write the complete JSON result to this path")
    args = parser.parse_args()
    defaults = {"smoke": (30.0, 2.0), "load": (60.0, 40.0), "stability": (300.0, 5.0)}
    duration, rate = defaults[args.mode]
    if args.duration is not None:
        duration = args.duration
    if args.request_rate is not None:
        rate = args.request_rate
    if any(port < 2 or port > 9 for port in args.manual_off_port):
        parser.error("--manual-off-port must be in the range 2..9")
    if any(port < 2 or port > 9 for port in args.activate_port):
        parser.error("--activate-port must be in the range 2..9")
    try:
        import serial
    except ImportError:
        print("pyserial is required", file=sys.stderr)
        return 2
    with serial.Serial(args.port, args.baud, timeout=0.01, write_timeout=1.0,
                       exclusive=True) as serial_port:
        view_by_name = {"rotating": None, "none": 0xFF, "l260009": L260009,
                        "runtime": RUNTIME, "health": HEALTH}
        result = Run(serial_port, args.mode, duration, rate,
                     view_by_name[args.fixed_view], not args.no_probes,
                     args.manual_off_port, args.activate_port).run()
    encoded_result = json.dumps(result, indent=2, sort_keys=True)
    if args.output is not None:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(encoded_result + "\n", encoding="utf-8")
    print(encoded_result)
    return 0 if all(result["checks"].values()) else 1


if __name__ == "__main__":
    raise SystemExit(main())
