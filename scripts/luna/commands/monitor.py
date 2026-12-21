"""Local Luna Monitor UART bridge and compact web server."""

from __future__ import annotations

import copy
import dataclasses
import json
import queue
import random
import struct
import threading
import time
import webbrowser
from collections import deque
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any
from urllib.parse import urlsplit

from ..context import RuntimeContext
from ..monitor_i18n import ui_message
from ..monitor_protocol import Frame, Parser, encode, decode_pit, decode_panic, decode_can_recovery
from ..terminal import Terminal

CORE, HEALTH, RUNTIME, LOGGING, L260009 = 0x00, 0x01, 0x02, 0x03, 0x80
# Explicitly qualified Luna releases sharing this codec. Do not accept an
# arbitrary newer release just because its heartbeat envelope can be decoded.
SUPPORTED_VERSIONS = {(0, 1, 1), (0, 1, 3)}
from ..monitor_projects.l260009 import L260009Mixin, COMMANDS, TAB, APPLICATION_ID as L260009_APPLICATION_ID
from ..monitor_projects import PROJECTS, PROJECT_TITLES
from ..monitor_projects import l260010
from ..monitor_projects.l260007 import Thermocouple, APPLICATION_ID as L260007_APPLICATION_ID


@dataclasses.dataclass(slots=True)
class PendingCommand:
    sub_id: int
    port: int
    payload: bytes | None = None
    target_generation: int | None = None
    target_session: int | None = None
    completed: threading.Event = dataclasses.field(default_factory=threading.Event)
    sequence: int | None = None
    error: str | None = None
    process: int = L260009
    deadline: float = dataclasses.field(default_factory=lambda: time.monotonic() + 1.0)


class MonitorBridge(L260009Mixin):
    """Single UART owner with a bounded HTTP-to-serial command mailbox."""

    def __init__(self, serial_module: Any, port: str, baud: int) -> None:
        self.serial_module = serial_module
        self.port = port
        self.baud = baud
        self.parser = Parser()
        self.host_session = random.SystemRandom().randrange(1, 2**32)
        self.sequence = random.SystemRandom().randrange(0, 2**16)
        self.commands: queue.Queue[PendingCommand] = queue.Queue(maxsize=32)
        self.stop_event = threading.Event()
        self.lock = threading.Lock()
        self.thread = threading.Thread(target=self._run, name="luna-monitor-uart", daemon=True)
        self.state: dict[str, Any] = {
            "connection": {"state": "disconnected", "reason": "starting"},
            "heartbeat": None,
            "identity": None,
            "manifest": [],
            "health": None,
            "runtime": None,
            "sensors": {},
            "can_buses": {},
            "settings": None,
            "diagnostics": {"crc_errors": 0, "oversize_frames": 0, "decode_errors": 0},
        }
        self.logs: deque[dict[str, Any]] = deque(maxlen=200)
        self.log_sequence = 0
        self.last_rx = 0.0
        self.last_heartbeat = 0.0
        self.target_session: int | None = None
        self.target_uptime_ms: int | None = None
        self.target_generation = 0
        self.flow_paused = False
        self.compatible = False
        self.application_id = None
        self.revision = 0
        self.records: dict[str, dict[str, Any]] = {}
        self.events: deque[dict[str, Any]] = deque(maxlen=512)
        self.event_sequence = 0
        self.observed_connection = "disconnected"
        self.health_window = deque(maxlen=64)
        self.thermocouple = Thermocouple()
        self.word_clock_colors = None
        self.word_clock_received = None
        self.word_clock_simulation = None
        self.word_clock_status_received = None
        self.word_clock_led_test = None
        self.word_clock_preview = None
        self.rtc_pending = None

    def rtc_command(self, body, *, acknowledge=False):
        if not isinstance(body, dict) or any(type(body.get(k)) is not int for k in ("target_session", "target_generation")):
            raise ValueError("RTC target session and generation must be integers")
        with self.lock:
            rtc = self.state.get("rtc") or {}
            record = self.records.get("rtc") or {}
            if (self._connection_locked()["state"] != "online" or not self.compatible or
                    not rtc.get("hardware") or time.monotonic()-record.get("received_monotonic", 0)>6 or
                    not any(p["id"]==CORE and p["capabilities"]&0x40 for p in self.state["manifest"])):
                raise RuntimeError("RTC target is unavailable or stale")
            if body.get("target_session") != self.target_session or body.get("target_generation") != self.target_generation:
                raise RuntimeError("RTC target changed; refresh the page")
            if self.rtc_pending is not None:
                raise RuntimeError("RTC update already pending")
            if acknowledge and not rtc.get("fault_unacknowledged"):
                raise RuntimeError("No RTC fault to acknowledge")
            command=PendingCommand(0x13 if acknowledge else 0x11,0,process=CORE,target_generation=self.target_generation,
                target_session=self.target_session,deadline=time.monotonic()+3)
            self.commands.put_nowait(command)
            self.rtc_pending=command
            return command

    def _send_rtc(self, serial_port, command):
        with self.lock:
            if (command.target_generation!=self.target_generation or command.target_session!=self.target_session or
                    self._connection_locked()["state"]!="online" or time.monotonic()>command.deadline):
                command.error="RTC target changed or command expired"
                command.completed.set()
                if self.rtc_pending is command:self.rtc_pending=None
                return
        try:
            payload=struct.pack("<II",command.target_session,self.host_session)
            if command.sub_id==0x11:
                payload+=struct.pack("<q",int(time.time()))
            command.sequence=self._write(serial_port,CORE,command.sub_id,payload)
        except (OSError,self.serial_module.SerialException) as error:
            command.error=str(error);command.completed.set()
            with self.lock:
                if self.rtc_pending is command:self.rtc_pending=None

    def _rtc_ack(self, payload):
        if len(payload)!=20 or payload[2]!=1:raise ValueError("RTC acknowledgement")
        sequence,schema,result,target,host,timestamp=struct.unpack("<HBBIIq",payload)
        with self.lock:
            command=self.rtc_pending
            if (command is None or sequence!=command.sequence or target!=command.target_session or
                    host!=self.host_session or command.target_generation!=self.target_generation):return
            operation="acknowledgement" if command.sub_id==0x13 else "update"
            command.error=None if result==0 else f"RTC {operation} rejected (status {result})"
            if command.sub_id==0x11:
                self.state["rtc_update"]={"result":result,"timestamp":str(timestamp),"sequence":sequence}
            command.completed.set();self.rtc_pending=None

    def word_clock_snapshot(self):
        with self.lock:
            connection = self._connection_locked()
            fresh = (self.application_id == l260010.APPLICATION_ID and connection["state"] == "online"
                     and self.word_clock_received is not None
                     and time.monotonic() - self.word_clock_received <= 3.0)
            status_fresh = (fresh and self.word_clock_status_received is not None
                            and time.monotonic() - self.word_clock_status_received <= 3.0)
            test = self.word_clock_led_test if fresh else None
            preview = self.word_clock_preview if status_fresh else None
            if preview and time.monotonic() - preview[0] > 3.0:
                preview = None
            test_phase = test[1] if test is not None and time.monotonic() - test[0] <= 3.0 else None
            return {"api_version": 1, "connection": connection, "generation": self.target_generation,
                    "data": {"matrix": l260010.matrix_letters(),
                             "colors": self.word_clock_colors if fresh else None,
                             "simulation_supported": status_fresh,
                             "simulation_minute": self.word_clock_simulation if status_fresh else None,
                             "led_test_phase": test_phase,
                             "preview": preview[1] if preview else None}}

    def word_clock_command(self, body, *, led_test=False, control=False):
        field = "mode" if control else "enabled" if led_test else "minute"
        if not isinstance(body, dict) or set(body) != {"target_session", "generation", field}:
            raise ValueError("Invalid word clock request")
        value = body[field]
        if type(body["target_session"]) is not int or type(body["generation"]) is not int:
            raise ValueError("Invalid word clock session")
        if led_test and type(value) is not bool:
            raise ValueError("Invalid LED test state")
        if control and value not in l260010.MODES:
            raise ValueError("Invalid word clock mode")
        if not control and not led_test and value is not None and (type(value) is not int or not 0 <= value < 1440):
            raise ValueError("Invalid simulation time")
        with self.lock:
            if (self.application_id != l260010.APPLICATION_ID or self._connection_locked()["state"] != "online"
                    or self.flow_paused or body["target_session"] != self.target_session
                    or body["generation"] != self.target_generation
                    or not any(p["id"] == l260010.PROCESS_ID and p["capabilities"] & 2 for p in self.state["manifest"])):
                raise RuntimeError("Word clock service or target session unavailable")
            if self.word_clock_led_test and self.word_clock_led_test[1] >= 6:
                raise RuntimeError("Wait for the commissioning sequence to finish")
            if control:
                if not self.word_clock_preview or time.monotonic() - self.word_clock_preview[0] > 3.0:
                    raise RuntimeError("Word clock preview unavailable")
                payload = struct.pack("<IIB", self.target_session, self.host_session, l260010.MODES.index(value))
            elif led_test:
                test = self.word_clock_led_test
                if test is None or time.monotonic() - test[0] > 3.0:
                    raise RuntimeError("LED test status unavailable")
                if value and self.word_clock_simulation is not None:
                    raise RuntimeError("End the simulation before starting the LED test")
                payload = struct.pack("<IIB", self.target_session, self.host_session, value)
            else:
                if value is not None and self.word_clock_led_test and self.word_clock_led_test[1]:
                    raise RuntimeError("End the LED test before starting the simulation")
                payload = struct.pack("<IIH", self.target_session, self.host_session,
                                      0xFFFF if value is None else value)
            command = PendingCommand(7 if control else 5 if led_test else 3, 0, payload=payload, process=l260010.PROCESS_ID,
                                     target_generation=self.target_generation, target_session=self.target_session)
            self.commands.put_nowait(command)
            return command

    def thermocouple_snapshot(self):
        with self.lock:
            online = (self.application_id == L260007_APPLICATION_ID and
                      self._connection_locked()["state"] == "online" and not self.flow_paused)
            return {"generation": self.target_generation, "bridge_id": self.host_session, "connection": self._connection_locked(),
                    "data": copy.deepcopy(self.thermocouple.snapshot(online))}

    def thermocouple_command(self, action, body):
        with self.lock:
            if not isinstance(body, dict):
                raise ValueError(ui_message("invalid_command", "en"))
            online = (self.application_id == L260007_APPLICATION_ID and self.compatible and
                      self._connection_locked()["state"] == "online" and not self.flow_paused and
                      any(p["id"] == 0x80 for p in self.state["manifest"]))
            if action not in ("zero", "cal", "offset"):
                raise ValueError(ui_message("unknown_thermocouple_operation", "en"))
            if action == "offset" and (type(body.get("generation")) is not int or
                    body["generation"] != self.target_generation or
                    type(body.get("bridge_id")) is not int or body["bridge_id"] != self.host_session):
                raise RuntimeError(ui_message("offset_sensor_changed"))
            payload = (self.thermocouple.prepare_offset(body["offset_k"], online, self.host_session) if action == "offset" else
                       self.thermocouple.prepare_cal(body["enabled"], online) if action == "cal"
                       else self.thermocouple.prepare_zero(online))
            command = PendingCommand({"cal":0x11, "zero":0x12, "offset":0x13}[action], 0, payload=payload,
                                     target_generation=self.target_generation, target_session=self.target_session)
            try:
                self.commands.put_nowait(command)
            except queue.Full:
                self.thermocouple.pending = None
                self.thermocouple.cal_pending = None
                self.thermocouple.offset_pending = None
                self.thermocouple.offset_message = "offset_unconfirmed"
                raise
            return command

    def project_supported(self) -> bool:
        return self.compatible and self.application_id in PROJECTS

    def _event_locked(self, kind: str, details: dict[str, Any]) -> None:
        self.event_sequence += 1
        self.events.append({"sequence": self.event_sequence, "kind": kind,
                            "received_unix_ms": int(time.time() * 1000),
                            "generation": self.target_generation,
                            "session_id": self.target_session, "details": details})

    def _publish_locked(self, key: str, old: Any, value: Any) -> None:
        """Called under the state lock, in the same transaction as the data write."""
        self.revision += 1
        self.records[key] = {"revision": self.revision,
                             "received_unix_ms": int(time.time() * 1000),
                             "received_monotonic": time.monotonic(),
                             "generation": self.target_generation,
                             "session_id": self.target_session}
        if isinstance(old, dict) and isinstance(value, dict):
            changes = {name: {"before": old[name], "after": new}
                       for name, new in value.items()
                       if name in old and old[name] != new and
                       (name in {"state", "status", "powered", "can_communication",
                                 "dewpoint_override", "missed_ticks", "budget_overruns",
                                 "dropped_fast_run", "reserve_uses", "extended_main_cycles",
                                 "dropped_main_frames", "third_main_frame_tasks",
                                 "fourth_main_frame_tasks", "receive_drops", "transmit_errors"}
                        or name in {"recovery_count", "recovery_state", "nox_missing"}
                        or "overrun" in name or "error" in name)}
            if changes:
                self._event_locked("record_change", {"record": key, "changes": changes})

    def _observe_connection_locked(self) -> None:
        state = self._connection_locked()["state"]
        if state != self.observed_connection:
            self._event_locked("connection", {"before": self.observed_connection, "after": state})
            self.observed_connection = state

    def diagnostic_snapshot(self) -> dict[str, Any]:
        """Atomic cache copy, not a simultaneous MCU measurement; GET never writes UART."""
        with self.lock:
            now = time.monotonic()
            connection = self._connection_locked()
            metadata = {}
            for key, record in self.records.items():
                age = max(0, int((now - record["received_monotonic"]) * 1000))
                category = key.split("/", 1)[0]
                threshold = {"heartbeat": 3000, "health": 6000, "runtime": 30000, "mcu": 6000, "rtc": 6000,
                             "sensors": 3000, "can_buses": 24000, "settings": 6000}.get(category)
                metadata[key] = {k: v for k, v in record.items() if k != "received_monotonic"}
                metadata[key].update({"age_ms": age, "stale_after_ms": threshold,
                                      "stale": connection["state"] != "online" or
                                      (threshold is not None and age > threshold)})
            return {"api_version": 1, "bridge_id": self.host_session,
                    "generation": self.target_generation, "revision": self.revision,
                    "captured_unix_ms": int(time.time() * 1000), "connection": connection,
                    "records": metadata, "event_cursor": self.event_sequence,
                    "timing_status": self._timing_locked(now, metadata),
                    "project_title_key": PROJECT_TITLES.get(self.application_id),
                    "data": copy.deepcopy(self.state)}

    def _timing_locked(self, now, metadata):
        def result(level, reason):
            return {"level": level, "reason": reason, "window_s": 60, "frequent_extensions": 3}
        if self.state.get("panic"):
            return result("red", ui_message("panic_fatal"))
        if metadata.get("health", {}).get("stale", True) or len(self.health_window) < 2:
            return result("unknown", ui_message("no_fresh_timing_observation"))
        recent = [item for item in self.health_window if now - item[0] <= 60]
        if len(recent) < 2:
            return result("unknown", ui_message("collecting_observation_window"))
        before, after = recent[0][1], recent[-1][1]
        required = ("extended_main_cycles", "dropped_main_frames", "budget_overruns")
        if any(k not in after or k not in before for k in required):
            return result("unknown", ui_message("firmware_does_not_provide_complete_timing_classification"))
        delta = lambda k: max(0, after.get(k, 0) - before.get(k, 0))
        extensions = delta("extended_main_cycles")
        if (extensions >= 3 or delta("dropped_main_frames") > extensions or
                delta("third_main_frame_tasks") or delta("fourth_main_frame_tasks") or
                (after.get("main_recovery_active") and after.get("main_recovery_frames_remaining", 5) <= 3)):
            return result("red", ui_message("frequent_main_extensions_or_additional_extension_window"))
        if extensions or after.get("main_recovery_active"):
            return result("orange", ui_message("main_in_first_extension_window"))
        if any(delta(k) for k in ("budget_overruns", "phase_budget_overruns", "missed_ticks",
                                  "dropped_fast_run", "pit_overruns", "pit_service_gaps")):
            return result("yellow", ui_message("timing_overruns_observed"))
        return result("green", ui_message("timing_normal"))

    def _history_locked(self, ring: deque, latest: int, after: int, limit: int) -> dict[str, Any]:
        oldest = ring[0]["sequence"] if ring else latest + 1
        records = [copy.deepcopy(item) for item in ring if item["sequence"] > after][:limit]
        return {"records": records, "next": records[-1]["sequence"] if records else min(after, latest),
                "oldest": oldest, "latest": latest, "lost": max(0, oldest - after - 1),
                "cursor_ahead": after > latest}

    def event_snapshot(self, after: int, limit: int) -> dict[str, Any]:
        with self.lock:
            return {"api_version": 1, "bridge_id": self.host_session,
                    "connection": self._connection_locked(),
                    "data": self._history_locked(self.events, self.event_sequence, after, limit)}

    def start(self) -> None:
        self.thread.start()

    def stop(self) -> None:
        self.stop_event.set()
        self.thread.join(timeout=3.0)

    def enqueue(self, sub_id: int, port: int, *, temperature: int | None = None) -> PendingCommand:
        with self.lock:
            processes = {item["id"] for item in self.state["manifest"]}
            online = self._connection_locked()["state"] == "online"
            settings_supported = any(p["id"] == L260009 and p["capabilities"] & 0x40
                                     for p in self.state["manifest"])
            generation, session = self.target_generation, self.target_session
        if not online or self.application_id != L260009_APPLICATION_ID or not self.project_supported() or self.flow_paused or L260009 not in processes:
            raise RuntimeError(ui_message("compatible_l260009_target_is_not_ready_for_commands", "en"))
        command = PendingCommand(sub_id, port)
        command.target_generation, command.target_session = generation, session
        if sub_id == 0x14:
            if type(temperature) is not int or not 30 <= temperature <= 500:
                raise ValueError(ui_message("temperature_c_must_be_an_integer_in_30_500", "en"))
            if not settings_supported:
                raise RuntimeError(ui_message("firmware_does_not_support_persistent_dewpoint_settings", "en"))
            command.payload = struct.pack("<h", temperature)
        self.commands.put_nowait(command)
        return command

    def snapshot(self, key: str | None = None) -> dict[str, Any]:
        with self.lock:
            data = copy.deepcopy(self.state if key is None else self.state.get(key))
            connection = self._connection_locked()
        return {"api_version": 1, "connection": connection, "data": data}

    def log_snapshot(self, after: int, limit: int) -> dict[str, Any]:
        with self.lock:
            data = self._history_locked(self.logs, self.log_sequence, after, limit)
            connection = self._connection_locked()
        return {"api_version": 1, "bridge_id": self.host_session,
                "connection": connection, "data": data}

    def _connection_locked(self) -> dict[str, Any]:
        age_ms = None if not self.last_rx else int((time.monotonic() - self.last_rx) * 1000)
        result = copy.deepcopy(self.state["connection"])
        result.update({"session_id": self.target_session, "age_ms": age_ms})
        if result["state"] in ("online", "busy") and age_ms is not None and age_ms > 3000:
            result.update({"state": "stale", "reason": ui_message("zeitu_berschreitung_beim_gera_te_heartbeat", "en")})
        return result

    def _set_connection(self, state: str, reason: str) -> None:
        with self.lock:
            self.state["connection"] = {"state": state, "reason": reason}
            self._observe_connection_locked()

    def _run(self) -> None:
        delay = 0.5
        while not self.stop_event.is_set():
            try:
                with self.serial_module.Serial(
                    self.port, self.baud, timeout=0.02, write_timeout=1.0, exclusive=True
                ) as serial_port:
                    delay = 0.5
                    self.parser = Parser()
                    self.compatible = False
                    self._set_connection("probing", ui_message("waiting_for_luna_monitor_heartbeat", "en"))
                    self._serial_loop(serial_port)
            except (OSError, self.serial_module.SerialException) as error:
                self._fail_commands(str(error))
                self._set_connection("disconnected", str(error))
                self.stop_event.wait(delay)
                delay = min(delay * 2.0, 5.0)

    def _serial_loop(self, serial_port: Any) -> None:
        next_host_heartbeat = 0.0
        next_health_request = 0.0
        next_runtime_request = 0.5
        next_mcu_request = 0.5
        next_rtc_request = 0.6
        next_can_request = 0.75
        next_can_bus = 0
        next_history_request = 0.0
        metadata_generation = -1
        next_metadata_request = 0.0
        scheduled_generation = -1
        details_generation = -1
        next_details_request = 0.0
        while not self.stop_event.is_set():
            waiting = serial_port.in_waiting
            data = serial_port.read(waiting if waiting else 1)
            if data:
                for frame in self.parser.feed(data):
                    self._accept(frame)
                with self.lock:
                    old_diagnostics = self.state["diagnostics"].copy()
                    self.state["diagnostics"]["crc_errors"] = self.parser.crc_errors
                    self.state["diagnostics"]["oversize_frames"] = self.parser.oversize_frames
                    if old_diagnostics != self.state["diagnostics"]:
                        self._publish_locked("diagnostics", old_diagnostics, self.state["diagnostics"])
            now = time.monotonic()
            with self.lock:
                self._observe_connection_locked()
            ready = self.compatible and self.target_session is not None
            adapter = PROJECTS.get(self.application_id) if ready else None
            project_process = adapter.PROCESS_ID if adapter else None
            if ready and scheduled_generation != self.target_generation:
                next_host_heartbeat = now
                next_health_request = now + 0.25
                next_can_request = now + 0.5
                next_history_request = now
                next_runtime_request = now + 0.75
                next_metadata_request = now
                next_details_request = now
                scheduled_generation = self.target_generation
            if ready and not self.flow_paused and now >= next_host_heartbeat:
                self._write(serial_port, CORE, 0x08,
                            struct.pack("<IBBB", self.host_session, 0,
                                        project_process if project_process is not None else CORE, 0))
                next_host_heartbeat = now + 1.0
            if ready and (self.state.get("heartbeat") or {}).get("flags", 0) & 8:
                # Keep advertising our interest, but do not burden the leased endpoint.
                continue
            if ready and not self.flow_paused and now >= next_health_request:
                self._write(serial_port, HEALTH, 0x02)
                next_health_request = now + 2.0
            if ready and not self.flow_paused and now >= next_runtime_request:
                self._write(serial_port, RUNTIME, 0x02)
                next_runtime_request = now + 10.0
            if (ready and not self.flow_paused and now >= next_mcu_request and
                    any(p["id"] == CORE and p["capabilities"] & 0x20 for p in self.state["manifest"])):
                self._write(serial_port, CORE, 0x0D)
                next_mcu_request = now + 2.0
            if (project_process is not None and not self.flow_paused and now >= next_can_request and
                    (adapter is not l260010 or any(p["id"] == project_process for p in self.state["manifest"]))):
                request, next_can_bus = adapter.poll_request(next_can_bus)
                self._write(serial_port, *request)
                if self.application_id == L260009_APPLICATION_ID and any(p["id"] == L260009 and p["capabilities"] & 0x40 for p in self.state["manifest"]):
                    self._write(serial_port, L260009, 0x06)
                next_can_request = now + adapter.POLL_SECONDS
            if (ready and self.application_id == L260007_APPLICATION_ID and not self.flow_paused and
                    now >= next_history_request):
                self._write(serial_port, 0x80, 4)
                next_history_request = now + 15.0
            if (ready and now >= next_metadata_request and
                    (metadata_generation != self.target_generation or
                     not self.state["manifest"] or self.state["identity"] is None)
                    and not self.flow_paused):
                self._write(serial_port, CORE, 0x02)
                self._write(serial_port, CORE, 0x04)
                metadata_generation = self.target_generation
                next_metadata_request = now + 2.0
            if (ready and not self.flow_paused and now >= next_details_request and
                    (details_generation != self.target_generation or self.state.get("metadata") is None) and
                    any(p["id"] == CORE and p["capabilities"] & 0x10 for p in self.state["manifest"])):
                self._write(serial_port, CORE, 0x0B)
                details_generation = self.target_generation
                next_details_request = now + 2.0
            if (ready and not self.flow_paused and now>=next_rtc_request and
                    any(p["id"]==CORE and p["capabilities"]&0x40 for p in self.state["manifest"])):
                self._write(serial_port,CORE,0x0F)
                next_rtc_request=now+2
            with self.lock:
                if self.rtc_pending is not None and now>self.rtc_pending.deadline:
                    self.rtc_pending.error="RTC acknowledgement timed out; result unknown"
                    self.rtc_pending.completed.set();self.rtc_pending=None
            self._drain_commands(serial_port)

    def _write(self, serial_port: Any, process: int, sub_id: int, payload: bytes = b"") -> int:
        sequence = self.sequence
        self.sequence = (sequence + 1) & 0xFFFF
        serial_port.write(encode(process, sub_id, sequence, payload))
        return sequence

    def _drain_commands(self, serial_port: Any) -> None:
        if self.flow_paused:
            return
        for _ in range(4):
            try:
                command = self.commands.get_nowait()
            except queue.Empty:
                return
            if command.process == CORE:
                self._send_rtc(serial_port,command)
                continue
            try:
                if command.target_generation is not None and command.target_generation != self.target_generation:
                    command.error = ui_message("target_generation_changed_before_transmission", "en")
                elif not self.project_supported() or PROJECTS[self.application_id].PROCESS_ID != command.process:
                    command.error = ui_message("project_changed_before_transmission", "en")
                elif time.monotonic() > command.deadline:
                    command.error = ui_message("command_expired_before_uart_transmission", "en")
                elif command.process == l260010.PROCESS_ID:
                    with self.lock:
                        current = (command.target_session == self.target_session and
                                   self._connection_locked()["state"] == "online")
                    if not current:
                        command.error = "Simulation target is offline or changed"
                    else:
                        command.sequence = self._write(serial_port, command.process, command.sub_id, command.payload)
                else:
                    if self.application_id == L260007_APPLICATION_ID:
                        with self.lock:
                            state = self.thermocouple.snapshot(self._connection_locked()["state"] == "online")
                            if command.sub_id == 0x12 and not (state["lab_fresh"] and state["lab"]["ready"] and state["cal_fresh"] and state["cal"]["enabled"]):
                                command.error = ui_message("laboratory_zero_no_longer_ready_fresh", "en")
                                self.thermocouple.pending = None
                                continue
                            if command.sub_id == 0x11 and not state["cal_fresh"]:
                                command.error = ui_message("cal_state_no_longer_fresh", "en")
                                continue
                            if command.sub_id == 0x13 and not (state["offset_fresh"] and state["fresh"] and
                                    state["cal_fresh"] and not state["cal"]["enabled"] and
                                    state["lab_fresh"] and state["lab"]["result"] != 1 and
                                    not state["cal_pending"] and not state["pending"]):
                                command.error = ui_message("offset_not_ready")
                                continue
                    command.sequence = self._write(
                        serial_port, L260009, command.sub_id,
                        command.payload if command.payload is not None else bytes([command.port]))
                    if self.application_id == L260007_APPLICATION_ID:
                        self._write(serial_port, 0x80, 2)
                    elif command.sub_id == 0x14:
                        self._write(serial_port, L260009, 0x06)
                    else:
                        self._write(serial_port, L260009, 0x02, bytes([command.port]))
            except (OSError, self.serial_module.SerialException) as error:
                command.error = str(error)
            finally:
                if command.error and self.application_id == L260007_APPLICATION_ID:
                    with self.lock:
                        self.thermocouple.pending = None
                        self.thermocouple.cal_pending = None
                        if command.sub_id == 0x13:
                            self.thermocouple.offset_pending = None
                            self.thermocouple.offset_message = "offset_unconfirmed"
                command.completed.set()

    def _fail_commands(self, reason: str) -> None:
        while True:
            try:
                command = self.commands.get_nowait()
            except queue.Empty:
                return
            command.error = reason
            command.completed.set()

    def _accept(self, frame: Frame) -> None:
        try:
            if frame.process == CORE and frame.sub_id == 0x0A:
                with self.lock:
                    self.state["panic"] = decode_panic(frame.payload)
                    self._publish_locked("panic", None, self.state["panic"])
                    self._event_locked("panic", copy.deepcopy(self.state["panic"]))
                    self.state["connection"] = {"state": "panic", "reason": ui_message("bina_rer_fatal_bericht", "en")}
                    self.compatible = False
                    self._observe_connection_locked()
                self._fail_commands(ui_message("target_entered_panic", "en"))
                return
            if frame.process == CORE and frame.sub_id == 0x01:
                self._heartbeat(frame.payload)
            elif frame.process == CORE and frame.sub_id == 0x03:
                self._manifest(frame.payload)
            elif frame.process == CORE and frame.sub_id == 0x05:
                self._identity(frame.payload)
            elif frame.process == CORE and frame.sub_id == 0x0C:
                self._metadata(frame.payload)
            elif frame.process == CORE and frame.sub_id == 0x0E:
                self._mcu(frame.payload)
            elif frame.process == CORE and frame.sub_id == 0x10:
                from ..rtc.monitor import decode
                item=decode(frame.payload)
                with self.lock:
                    self._publish_locked("rtc",self.state.get("rtc"),item)
                    self.state["rtc"]=item
            elif frame.process == CORE and frame.sub_id == 0x12:
                self._rtc_ack(frame.payload)
            elif frame.process == CORE and frame.sub_id in (0x06, 0x07):
                self.flow_paused = frame.sub_id == 0x06
            elif frame.process == HEALTH and frame.sub_id == 0x01:
                self._health(frame.payload)
            elif frame.process == RUNTIME and frame.sub_id == 0x01:
                self._runtime(frame.payload)
            elif (self.compatible and self.application_id == l260010.APPLICATION_ID
                  and frame.process == l260010.PROCESS_ID and frame.sub_id == 1):
                colors = l260010.decode_snapshot(frame.payload)
                with self.lock:
                    self.word_clock_colors = colors
                    self.word_clock_received = time.monotonic()
            elif (self.compatible and self.application_id == l260010.APPLICATION_ID
                  and frame.process == l260010.PROCESS_ID and frame.sub_id == 4):
                minute, = struct.unpack("<H", frame.payload)
                if minute != 0xFFFF and minute >= 1440:
                    raise ValueError("Invalid simulated minute")
                with self.lock:
                    self.word_clock_simulation = None if minute == 0xFFFF else minute
                    self.word_clock_status_received = time.monotonic()
            elif (self.compatible and self.application_id == l260010.APPLICATION_ID
                  and frame.process == l260010.PROCESS_ID and frame.sub_id == 6):
                phase, = struct.unpack("<B", frame.payload)
                if phase > 8:
                    raise ValueError("Invalid LED test phase")
                with self.lock:
                    self.word_clock_led_test = (time.monotonic(), phase)
            elif (self.compatible and self.application_id == l260010.APPLICATION_ID
                  and frame.process == l260010.PROCESS_ID and frame.sub_id == 8):
                preview = l260010.decode_preview(frame.payload)
                with self.lock:
                    self.word_clock_preview = (time.monotonic(), preview)
            elif self.project_supported() and self.application_id == L260007_APPLICATION_ID and frame.process == 0x80:
                with self.lock:
                    self.thermocouple.accept(frame.sub_id, frame.payload)
            elif self.compatible and self.application_id == L260009_APPLICATION_ID and frame.process == L260009 and frame.sub_id == 0x01:
                self._sensor(frame.payload)
            elif self.compatible and self.application_id == L260009_APPLICATION_ID and frame.process == L260009 and frame.sub_id == 0x03:
                self._can(frame.payload)
            elif self.compatible and self.application_id == L260009_APPLICATION_ID and frame.process == L260009 and frame.sub_id == 0x05:
                self._settings(frame.payload)
            elif frame.process == LOGGING and frame.sub_id == 0x01 and len(frame.payload) >= 4:
                self._log(frame.payload[4:].decode("utf-8", "replace"))
        except (ValueError, struct.error):
            with self.lock:
                old_diagnostics = self.state["diagnostics"].copy()
                self.state["diagnostics"]["decode_errors"] += 1
                self._publish_locked("diagnostics", old_diagnostics, self.state["diagnostics"])

    def _heartbeat(self, payload: bytes) -> None:
        if len(payload) not in (44, 48):
            raise ValueError("heartbeat length")
        fields = struct.unpack_from("<BBBIIQHHIIIHIHB", payload)
        item = {"version": list(fields[:3]), "application_id": fields[3],
                "session_id": fields[4], "uptime_ms": fields[5],
                "cpu_average_percent": fields[6] / 10,
                "cpu_peak_percent": fields[7] / 10, "ram_free": fields[8],
                "ram_total": fields[9], "dropped_fast_run": fields[10],
                "flags": fields[11], "last_error": fields[12],
                "restart_count": fields[13], "process_count": fields[14]}
        now = time.monotonic()
        compatible = tuple(item["version"]) in SUPPORTED_VERSIONS
        with self.lock:
            restarted = (self.target_uptime_ms is not None and
                         item["uptime_ms"] < self.target_uptime_ms)
            if self.target_session != item["session_id"] or restarted:
                self.target_generation += 1
                self.records.clear()
                self.health_window.clear()
                self.thermocouple = Thermocouple()
                self.word_clock_colors = None
                self.word_clock_received = None
                self.word_clock_simulation = None
                self.word_clock_status_received = None
                self.word_clock_led_test = None
                self.word_clock_preview = None
                self.state["health"] = None
                self.state.pop("metadata", None)
                self.state.pop("mcu", None)
                self.state.pop("rtc", None)
                self.state.pop("rtc_update", None)
                if self.rtc_pending is not None:
                    self.rtc_pending.error="RTC target session changed"
                    self.rtc_pending.completed.set();self.rtc_pending=None
                self.state["heartbeat"] = None
                self.state["runtime"] = None
                self.state.pop("panic", None)
                self._fail_commands(ui_message("target_generation_changed", "en"))
                self.state["sensors"] = {}
                self.state["can_buses"] = {}
                self.state["settings"] = None
                self.state["manifest"] = []
                self.state["identity"] = None
                if restarted:
                    self.state["diagnostics"]["target_restarts"] = (
                        self.state["diagnostics"].get("target_restarts", 0) + 1)
            self.target_session = item["session_id"]
            self.application_id = item["application_id"]
            if not self.records:
                self._event_locked("target_generation", {"uptime_regressed": restarted})
            self.target_uptime_ms = item["uptime_ms"]
            self.last_rx = now
            self.last_heartbeat = now
            self._publish_locked("heartbeat", self.state["heartbeat"], item)
            self.state["heartbeat"] = item
            self.compatible = compatible
            self.state["connection"] = ({"state": "online", "reason": ui_message("heartbeat_empfangen", "en")}
                                        if compatible else
                                        {"state": "incompatible", "reason": ui_message("nicht_unterstu_tzte_version_oder_anwendung", "en")})
            if compatible and item["flags"] & 8:
                self.state["connection"] = {"state": "busy", "reason": ui_message("monitor_busy", "en")}
                self._fail_commands(ui_message("monitor_busy", "en"))
            self._observe_connection_locked()

    def _manifest(self, payload: bytes) -> None:
        if len(payload) < 3 or len(payload) != 3 + 2 * payload[2]:
            raise ValueError("manifest length")
        processes = [{"id": payload[3 + 2 * index], "capabilities": payload[4 + 2 * index]}
                     for index in range(payload[2])]
        with self.lock:
            self._publish_locked("manifest", self.state["manifest"], processes)
            self.state["manifest"] = processes

    def _mcu(self, payload: bytes) -> None:
        if len(payload) < 14 or payload[2] not in (1, 2) or len(payload) < 14 + payload[13]:
            raise ValueError("MCU snapshot schema/length")
        if payload[3] > 2 or payload[4] > 1:
            raise ValueError("MCU watchdog state")
        end = 14 + payload[13]
        item = {"name": payload[14:end].decode("utf-8", "replace"),
                "recovery": ("unsupported", "local_soc_reset", "host_supervised")[payload[3]],
                "local_watchdog_armed": bool(payload[4]),
                "feeds": struct.unpack_from("<I", payload, 5)[0],
                "failures": struct.unpack_from("<I", payload, 9)[0],
                "memory_scope": "image_heap"}
        if payload[2] == 2:
            if len(payload) < end + 1 or payload[end] > 16 or len(payload) != end + 14 + payload[end]:
                raise ValueError("MCU hardware inventory length")
            uid_end = end + 1 + payload[end]
            cpu, ram, flash, cores = struct.unpack_from("<IIIB", payload, uid_end)
            item.update(serial_number=payload[end+1:uid_end].hex().upper() or None,
                        cpu_hz=cpu, ram_bytes=ram, flash_bytes=flash, cores=cores)
        elif len(payload) != end:
            raise ValueError("MCU snapshot trailing data")
        with self.lock:
            self._publish_locked("mcu", self.state.get("mcu"), item)
            self.state["mcu"] = item

    def _metadata(self, payload: bytes) -> None:
        if len(payload) < 10 or payload[2] != 1:
            raise ValueError("metadata schema")
        offset = 3
        item = {}
        for field in ("firmware_version", "zephyr_version"):
            if offset >= len(payload):
                raise ValueError("metadata string")
            size = payload[offset]
            offset += 1
            if offset + size > len(payload):
                raise ValueError("metadata string size")
            item[field] = payload[offset:offset + size].decode("utf-8", "replace")
            offset += size
        if len(payload) != offset + 6:
            raise ValueError("metadata resources")
        item["resources"] = dict(zip(("uart", "i2c", "can"),
                                     (None if n == 65535 else n for n in struct.unpack_from("<HHH", payload, offset))))
        with self.lock:
            self._publish_locked("metadata", self.state.get("metadata"), item)
            self.state["metadata"] = item

    def _identity(self, payload: bytes) -> None:
        if len(payload) < 4:
            raise ValueError("identity length")
        app_size = payload[2]
        build_offset = 3 + app_size
        if build_offset >= len(payload):
            raise ValueError("identity application length")
        build_size = payload[build_offset]
        if build_offset + 1 + build_size != len(payload):
            raise ValueError("identity build length")
        item = {"application": payload[3:build_offset].decode("utf-8", "replace"),
                "build": payload[build_offset + 1:].decode("utf-8", "replace")}
        with self.lock:
            self._publish_locked("identity", self.state["identity"], item)
            self.state["identity"] = item

    def _health(self, payload: bytes) -> None:
        if len(payload) not in (95, 124, 132, 160):
            raise ValueError("health length")
        item = {"uptime_ms": struct.unpack_from("<Q", payload, 2)[0],
                "cpu_average_percent": struct.unpack_from("<H", payload, 10)[0] / 10,
                "cpu_peak_percent": struct.unpack_from("<H", payload, 12)[0] / 10,
                "scheduler_average_percent": struct.unpack_from("<H", payload, 14)[0] / 10,
                "scheduler_peak_percent": struct.unpack_from("<H", payload, 16)[0] / 10,
                "missed_ticks": struct.unpack_from("<I", payload, 18)[0],
                "budget_overruns": struct.unpack_from("<I", payload, 22)[0],
                "ram_free": struct.unpack_from("<I", payload, 27)[0],
                "ram_total": struct.unpack_from("<I", payload, 31)[0],
                "uart_rx_overruns": struct.unpack_from("<I", payload, 59)[0]}
        if len(payload) >= 124:
            item.update({"dropped_fast_run": struct.unpack_from("<I", payload, 95)[0],
                         "maximum_fast_run_gap_ticks": struct.unpack_from("<I", payload, 99)[0],
                         "phase_budget_overruns": struct.unpack_from("<I", payload, 103)[0],
                         "reserve_uses": struct.unpack_from("<I", payload, 107)[0],
                         "extended_main_cycles": struct.unpack_from("<I", payload, 111)[0],
                         "dropped_main_frames": struct.unpack_from("<I", payload, 115)[0],
                         "main_recovery_frames_remaining": struct.unpack_from("<I", payload, 119)[0],
                         "main_recovery_active": bool(payload[123])})
        if len(payload) >= 132:
            item.update({"third_main_frame_tasks": struct.unpack_from("<I", payload, 124)[0],
                         "fourth_main_frame_tasks": struct.unpack_from("<I", payload, 128)[0]})
        if len(payload) >= 160:
            item.update(decode_pit(payload))
        with self.lock:
            self._publish_locked("health", self.state["health"], item)
            self.state["health"] = item
            self.health_window.append((time.monotonic(), item.copy()))

    def _runtime(self, payload: bytes) -> None:
        if len(payload) not in (45, 74, 82):
            raise ValueError("runtime length")
        frequency = struct.unpack_from("<I", payload, 3)[0]
        cycles_to_us = lambda offset: round(struct.unpack_from("<I", payload, offset)[0] * 1e6 / frequency, 1) if frequency else None
        item = {"valid": bool(payload[2]), "frequency_hz": frequency,
                "cpu_average_percent": struct.unpack_from("<H", payload, 7)[0] / 10,
                "cpu_peak_percent": struct.unpack_from("<H", payload, 9)[0] / 10,
                "scheduler_average_percent": struct.unpack_from("<H", payload, 11)[0] / 10,
                "scheduler_peak_percent": struct.unpack_from("<H", payload, 13)[0] / 10,
                "tick_jitter_max_us": cycles_to_us(15), "scheduler_wake_max_us": cycles_to_us(19),
                "missed_ticks": struct.unpack_from("<I", payload, 23)[0],
                "budget_overruns": struct.unpack_from("<I", payload, 27)[0]}
        if len(payload) >= 74:
            item.update({"dropped_fast_run": struct.unpack_from("<I", payload, 45)[0],
                         "maximum_fast_run_gap_ticks": struct.unpack_from("<I", payload, 49)[0],
                         "phase_budget_overruns": struct.unpack_from("<I", payload, 53)[0],
                         "reserve_uses": struct.unpack_from("<I", payload, 57)[0],
                         "extended_main_cycles": struct.unpack_from("<I", payload, 61)[0],
                         "dropped_main_frames": struct.unpack_from("<I", payload, 65)[0],
                         "main_recovery_frames_remaining": struct.unpack_from("<I", payload, 69)[0],
                         "main_recovery_active": bool(payload[73])})
        if len(payload) >= 82:
            item.update({"third_main_frame_tasks": struct.unpack_from("<I", payload, 74)[0],
                         "fourth_main_frame_tasks": struct.unpack_from("<I", payload, 78)[0]})
        with self.lock:
            self._publish_locked("runtime", self.state["runtime"], item)
            self.state["runtime"] = item


    def _log(self, message: str) -> None:
        with self.lock:
            self.log_sequence += 1
            self.logs.append({"sequence": self.log_sequence, "message": message,
                              "generation": self.target_generation, "session_id": self.target_session,
                              "received_unix_ms": int(time.time() * 1000)})


class MonitorConsoleStatus:
    """Timestamped changes from cached state; never opens or polls the UART."""

    def __init__(self, bridge, emit=None):
        self.bridge = bridge
        self.emit = emit or (lambda line: print(line, flush=True))
        self.previous = None

    def poll(self):
        snapshot = self.bridge.snapshot()
        connection, data = snapshot["connection"], snapshot["data"]
        state = connection["state"]
        if state in ("online", "busy", "incompatible"):
            heartbeat = data.get("heartbeat") or {}
            version = ".".join(str(v) for v in heartbeat.get("version", [])) or "unbekannt"
            project = heartbeat.get("application_id")
            identity = f"0x{project:08X}" if project is not None else "unbekannt"
            mcu = (data.get("mcu") or {}).get("name", "noch nicht gemeldet")
            # Device strings must not inject terminal controls or extra log lines.
            mcu = "".join(c if c.isprintable() else "?" for c in str(mcu))[:120]
            label = {"online": "Verbunden", "busy": "Verbunden (belegt)",
                     "incompatible": "Inkompatible Luna-Version"}[state]
            message = f"{label} | ID {identity} | Luna {version} | MCU {mcu}"
            key = (state, connection.get("session_id"), message)
        else:
            message = "Keine Verbindung"
            key = ("offline",)
        if key != self.previous:
            self.previous = key
            self.emit(f"[{time.strftime('%Y-%m-%d %H:%M:%S')}] {message}")


class MonitorHTTPServer(ThreadingHTTPServer):
    """Bound HTTP workers independently of the single UART actor."""
    daemon_threads = True

    def __init__(self, *args, **kwargs):
        self.slots = threading.BoundedSemaphore(16)
        self.console_status = None
        super().__init__(*args, **kwargs)

    def service_actions(self):
        # Runs even without browser requests, so heartbeat expiry is visible.
        if self.console_status is not None:
            self.console_status.poll()

    def process_request(self, request, client_address):
        if not self.slots.acquire(blocking=False):
            self.shutdown_request(request)
            return
        request.settimeout(3.0)
        try:
            super().process_request(request, client_address)
        except Exception:
            self.slots.release()
            raise

    def process_request_thread(self, request, client_address):
        try:
            super().process_request_thread(request, client_address)
        finally:
            self.slots.release()


def _handler(bridge: MonitorBridge, web_file: Path, updater=None) -> type[BaseHTTPRequestHandler]:
    class Handler(BaseHTTPRequestHandler):
        server_version = "LunaMonitor/1"

        def log_message(self, _format: str, *_args: Any) -> None:
            return

        def do_GET(self) -> None:  # noqa: N802 - BaseHTTPRequestHandler API
            path = urlsplit(self.path)
            if path.path == "/api/v1/update":
                self._json(HTTPStatus.OK, updater.snapshot() if updater else {"state": "disabled"})
                return
            if path.path == "/firmware-update.js":
                self._bytes(HTTPStatus.OK, (web_file.parent / "firmware-update.js").read_bytes(), "text/javascript")
                return
            if path.path in ("/", "/index.html"):
                self._bytes(HTTPStatus.OK, web_file.read_bytes(), "text/html; charset=utf-8")
            elif path.path == "/api/v1/manifest":
                self._json(HTTPStatus.OK, bridge.snapshot("manifest"))
            elif path.path == "/api/v1/diagnostics":
                self._json(HTTPStatus.OK, bridge.diagnostic_snapshot())
            elif path.path == "/api/v1/tabs":
                with bridge.lock:
                    adapter = PROJECTS.get(bridge.application_id) if bridge.compatible else None
                    tabs = []
                    if adapter and (adapter is l260010 or adapter.PROCESS_ID is None or any(
                            p["id"] == adapter.PROCESS_ID for p in bridge.state["manifest"])):
                        tabs = [adapter.TAB]
                self._json(HTTPStatus.OK, {"api_version": 1, "data": tabs})
            elif path.path == "/api/v1/word-clock":
                self._json(HTTPStatus.OK, bridge.word_clock_snapshot())
            elif path.path == "/api/v1/thermocouple":
                self._json(HTTPStatus.OK, bridge.thermocouple_snapshot())
            elif path.path in ("/locales/de.json", "/locales/en.json"):
                asset = web_file.parent / path.path.lstrip("/")
                self._bytes(HTTPStatus.OK, asset.read_bytes(), "application/json; charset=utf-8")
            elif path.path in ("/i18n.js", "/expert-mode.js", "/luna_banner.png", "/luna_background.png", "/projects/l260009.html", "/projects/l260009.js", "/projects/l260007.html", "/projects/l260007.js", "/projects/l260010.html", "/projects/l260010.js"):
                name = path.path.rsplit("/", 1)[1]
                asset = web_file.parent / name
                if not asset.is_file():
                    self._json(HTTPStatus.NOT_FOUND, {"error": ui_message("asset_unavailable", "en")})
                else:
                    self._bytes(HTTPStatus.OK, asset.read_bytes(),
                                "image/png" if name.endswith(".png") else
                                "text/javascript; charset=utf-8" if name.endswith(".js") else "text/html; charset=utf-8")
            elif path.path == "/api/v1/health":
                self._json(HTTPStatus.OK, bridge.snapshot("health"))
            elif path.path == "/api/v1/system":
                state = bridge.snapshot()
                state["data"] = {key: state["data"].get(key) for key in
                                 ("heartbeat", "identity", "metadata", "mcu", "rtc", "rtc_update", "diagnostics", "panic")}
                self._json(HTTPStatus.OK, state)
            elif path.path == "/api/v1/runtime":
                self._json(HTTPStatus.OK, bridge.snapshot("runtime"))
            elif path.path == "/api/v1/processes/128":
                state = bridge.snapshot()
                state["data"] = {key: state["data"][key] for key in ("sensors", "can_buses", "settings")}
                self._json(HTTPStatus.OK, state)
            elif path.path == "/api/v1/processes/128/objects/settings":
                state = bridge.diagnostic_snapshot()
                state["data"] = state["data"]["settings"]
                self._json(HTTPStatus.OK, state)
            elif path.path.startswith("/api/v1/processes/128/objects/"):
                try:
                    port = int(path.path.rsplit("/", 1)[1])
                    if port not in range(2, 10):
                        raise ValueError
                except ValueError:
                    self._json(HTTPStatus.NOT_FOUND, {"error": ui_message("unknown_sensor_port", "en")})
                    return
                state = bridge.snapshot()
                state["data"] = state["data"]["sensors"].get(str(port))
                self._json(HTTPStatus.OK, state)
            elif path.path in ("/api/v1/logs", "/api/v1/events"):
                try:
                    values = dict(part.split("=", 1) for part in path.query.split("&") if "=" in part)
                    after = max(0, int(values.get("after", "0")))
                    limit = min(200, max(1, int(values.get("limit", "100"))))
                except ValueError:
                    self._json(HTTPStatus.BAD_REQUEST, {"error": ui_message("invalid_log_cursor", "en")})
                    return
                snapshot = bridge.event_snapshot if path.path.endswith("events") else bridge.log_snapshot
                self._json(HTTPStatus.OK, snapshot(after, limit))
            else:
                self._json(HTTPStatus.NOT_FOUND, {"error": ui_message("not_found", "en")})

        def do_POST(self) -> None:  # noqa: N802 - BaseHTTPRequestHandler API
            word_clock_action = urlsplit(self.path).path
            if word_clock_action in ("/api/v1/word-clock/simulation", "/api/v1/word-clock/led-test",
                                     "/api/v1/word-clock/control"):
                try:
                    origin = self.headers.get("Origin")
                    if self.headers.get("Sec-Fetch-Site") == "cross-site" or (origin and
                            urlsplit(origin).netloc != self.headers.get("Host")):
                        raise ValueError("cross_origin_request_denied")
                    length = int(self.headers.get("Content-Length", "0"))
                    if not 1 <= length <= 256:
                        raise ValueError("invalid_body_size")
                    command = bridge.word_clock_command(json.loads(self.rfile.read(length)),
                                                        led_test=word_clock_action.endswith("/led-test"),
                                                        control=word_clock_action.endswith("/control"))
                    if not command.completed.wait(1.5) or command.error:
                        self._json(HTTPStatus.SERVICE_UNAVAILABLE, {"error": command.error or "UART transmission unconfirmed"})
                    else:
                        self._json(HTTPStatus.ACCEPTED, {"status": "sent"})
                except (ValueError, TypeError) as error:
                    self._json(HTTPStatus.BAD_REQUEST, {"error": str(error)})
                except (RuntimeError, queue.Full) as error:
                    self._json(HTTPStatus.CONFLICT, {"error": str(error)})
                return
            rtc_action=urlsplit(self.path).path
            if rtc_action in ("/api/v1/rtc/set-pc-time", "/api/v1/rtc/acknowledge-fault"):
                try:
                    origin=self.headers.get("Origin")
                    if self.headers.get("Sec-Fetch-Site")=="cross-site" or (origin and urlsplit(origin).netloc!=self.headers.get("Host")):
                        raise ValueError("cross_origin_request_denied")
                    length=int(self.headers.get("Content-Length","0"))
                    if not 1<=length<=256:raise ValueError("invalid_body_size")
                    command=bridge.rtc_command(json.loads(self.rfile.read(length)),
                                               acknowledge=rtc_action.endswith("/acknowledge-fault"))
                    if not command.completed.wait(3.5) or command.error:
                        self._json(HTTPStatus.SERVICE_UNAVAILABLE,{"error":command.error or "RTC acknowledgement timeout; result unknown"})
                    else:self._json(HTTPStatus.OK,{"status":"acknowledged" if command.sub_id==0x13 else "updated"})
                except (ValueError,TypeError,KeyError) as error:
                    self._json(HTTPStatus.BAD_REQUEST,{"error":str(error)})
                except (RuntimeError,queue.Full) as error:
                    self._json(HTTPStatus.CONFLICT,{"error":str(error)})
                return
            if urlsplit(self.path).path.startswith("/api/v1/update/"):
                try:
                    if updater is None:
                        raise RuntimeError("update_disabled")
                    origin = self.headers.get("Origin")
                    if self.headers.get("Sec-Fetch-Site") == "cross-site" or (origin and
                            urlsplit(origin).netloc != self.headers.get("Host")):
                        raise ValueError("cross_origin_request_denied")
                    length = int(self.headers.get("Content-Length", "0"))
                    action = urlsplit(self.path).path.rsplit("/", 1)[1]
                    from ..firmware_bundle import MAX_BUNDLE_BYTES
                    limit = MAX_BUNDLE_BYTES if action == "preview" else 256
                    if not 1 <= length <= limit:
                        raise ValueError("invalid_body_size")
                    data = self.rfile.read(length)
                    if len(data) != length:
                        raise ValueError("truncated_body")
                    if action == "preview":
                        updater.stage(data, self.headers.get("X-Luna-Expert") == "1")
                    elif action == "start":
                        updater.start(json.loads(data)["token"])
                    else:
                        raise ValueError("unknown_update_action")
                    self._json(HTTPStatus.ACCEPTED, updater.snapshot())
                except (ValueError, KeyError, TypeError, RuntimeError) as error:
                    self._json(HTTPStatus.BAD_REQUEST, {"error": str(error)})
                return
            if urlsplit(self.path).path.startswith("/api/v1/thermocouple/"):
                try:
                    length = int(self.headers.get("Content-Length", "0"))
                    if not 1 <= length <= 1024:
                        raise ValueError(ui_message("invalid_body_size", "en"))
                    if self.headers.get("Sec-Fetch-Site") == "cross-site":
                        raise ValueError(ui_message("cross_origin_request_denied", "en"))
                    origin = self.headers.get("Origin")
                    if origin and urlsplit(origin).netloc != self.headers.get("Host"):
                        raise ValueError(ui_message("cross_origin_request_denied", "en"))
                    action = urlsplit(self.path).path.rsplit("/", 1)[1]
                    command = bridge.thermocouple_command(action, json.loads(self.rfile.read(length)))
                    if not command.completed.wait(1.5) or command.error:
                        self._json(HTTPStatus.SERVICE_UNAVAILABLE, {"error": command.error or ui_message("serial_actor_unavailable", "en")})
                    else:
                        self._json(HTTPStatus.ACCEPTED, {"status": "pending observation"})
                except (ValueError, KeyError, TypeError) as error:
                    self._json(HTTPStatus.BAD_REQUEST, {"error": str(error)})
                except (RuntimeError, queue.Full) as error:
                    self._json(HTTPStatus.CONFLICT, {"error": str(error)})
                return
            parts = urlsplit(self.path).path.strip("/").split("/")
            if len(parts) != 8 or parts[:5] != ["api", "v1", "processes", "128", "objects"] or parts[6] != "commands":
                self._json(HTTPStatus.NOT_FOUND, {"error": ui_message("not_found", "en")})
                return
            try:
                length = int(self.headers.get("Content-Length", "0"))
                if length < 1 or length > 1024:
                    raise ValueError(ui_message("invalid_body_size", "en"))
                body = json.loads(self.rfile.read(length))
                if parts[5] == "settings" and parts[7] == "dewpoint":
                    command = bridge.enqueue(0x14, 0, temperature=body["temperature_c"])
                else:
                    port = int(parts[5])
                    enabled = body["enabled"]
                    if not isinstance(enabled, bool) or port not in range(2, 10):
                        raise ValueError(ui_message("invalid_command", "en"))
                    sub_id = COMMANDS[(parts[7], enabled)]
                    command = bridge.enqueue(sub_id, port)
            except (ValueError, KeyError, TypeError, json.JSONDecodeError):
                self._json(HTTPStatus.BAD_REQUEST, {"error": ui_message("expected_sensor_port_2_9_with_enabled_boolean_or_settings_dewpoint_w", "en")})
                return
            except RuntimeError as error:
                self._json(HTTPStatus.CONFLICT, {"error": str(error)})
                return
            except queue.Full:
                self._json(HTTPStatus.SERVICE_UNAVAILABLE, {"error": ui_message("command_queue_full", "en")})
                return
            if not command.completed.wait(1.5):
                self._json(HTTPStatus.SERVICE_UNAVAILABLE, {"error": ui_message("serial_actor_unavailable", "en")})
            elif command.error is not None:
                self._json(HTTPStatus.SERVICE_UNAVAILABLE, {"error": command.error})
            else:
                self._json(HTTPStatus.ACCEPTED, {"status": "pending observation",
                                                "sequence": command.sequence,
                                                "bridge_id": bridge.host_session,
                                                "generation": command.target_generation,
                                                "session_id": command.target_session})

        def _json(self, status: HTTPStatus, value: Any) -> None:
            self._bytes(status, json.dumps(value, separators=(",", ":")).encode(), "application/json")

        def _bytes(self, status: HTTPStatus, data: bytes, content_type: str) -> None:
            self.send_response(status)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Content-Security-Policy", "default-src 'self'; style-src 'self' 'unsafe-inline'; script-src 'self' 'unsafe-inline'")
            self.end_headers()
            self.wfile.write(data)

    return Handler


def run(port: str, baud: int, host: str, http_port: int, open_browser: bool,
        context: RuntimeContext, terminal: Terminal, update_port: str | None = None) -> int:
    try:
        import serial
    except ImportError:
        print(terminal.red("pyserial is required; rerun the Luna bootstrap dependency setup"))
        return 2
    web_file = context.repository / "scripts" / "luna" / "web" / "monitor.html"
    bridge = MonitorBridge(serial, port, baud)
    updater = None
    if update_port:
        if Path(port).resolve() == Path(update_port).resolve():
            print(terminal.red("Update and debug must use different ports"))
            return 2
        from ..firmware_update_actor import FirmwareUpdateActor
        key = context.repository / "src/apps/L260007_V40/MCXA156_0/C0_M33F/keys/l260007_v40-dev-rsa-2048-public.pem"
        updater = FirmwareUpdateActor(update_port, key.read_bytes())
    try:
        server = MonitorHTTPServer((host, http_port), _handler(bridge, web_file, updater))
    except OSError as error:
        if updater:
            updater.stop()
        print(terminal.red(f"Cannot start monitor web server: {error}"))
        return 2
    server.daemon_threads = True
    url = f"http://{host}:{server.server_address[1]}/"
    print(f" + monitor UART: {terminal.bright_green(port)} at {baud} baud")
    print(f" + monitor web:  {terminal.bright_green(url)}")
    versions = ", ".join(".".join(map(str, v)) for v in sorted(SUPPORTED_VERSIONS))
    print(f" + unterstützte Luna-Versionen: {versions}")
    print(" + stop with Ctrl+C")
    server.console_status = MonitorConsoleStatus(bridge)
    server.console_status.poll()
    bridge.start()
    if open_browser:
        webbrowser.open(url)
    try:
        server.serve_forever(poll_interval=0.25)
    except KeyboardInterrupt:
        print("\n + stopping Luna Monitor")
    finally:
        server.server_close()
        bridge.stop()
        if updater:
            updater.stop()
    return 0
