"""Regression tests for shared, read-only diagnosis.
SPDX-License-Identifier: Apache-2.0
"""
import contextlib
import io
import json
import struct
import threading
import time
import unittest
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from http.server import ThreadingHTTPServer
from pathlib import Path

from scripts.luna.commands.monitor import MonitorBridge, MonitorConsoleStatus, MonitorHTTPServer, _handler, L260009_APPLICATION_ID
from scripts.luna.monitor_http_test import counter_deltas, run
from scripts.luna.monitor_protocol import Frame, Parser
from scripts.luna.monitor_projects import l260010


def heartbeat(session=1, uptime=100, application_id=L260009_APPLICATION_ID):
    return struct.pack("<BBBIIQHHIIIHIHB", 0, 1, 1, application_id,
                       session, uptime, 0, 0, 0, 0, 0, 0, 0, 0, 1)


class DiagnosticTest(unittest.TestCase):
    def test_console_connection_transitions(self):
        lines = []
        status = MonitorConsoleStatus(self.bridge, lines.append)
        packet = bytearray(heartbeat())
        packet[:3] = bytes((0, 1, 3))
        self.bridge._heartbeat(packet)
        status.poll()
        self.assertRegex(lines[-1], r"^\[\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\] Verbunden")
        self.assertIn(f"ID 0x{L260009_APPLICATION_ID:08X} | Luna 0.1.3", lines[-1])
        status.poll()
        self.assertEqual(len(lines), 1)
        name = b"NXP MCXN947\n\x1b"
        self.bridge._mcu(struct.pack("<HBBBII B", 7, 1, 2, 0, 12, 3, len(name)) + name)
        status.poll()
        self.assertIn("MCU NXP MCXN947??", lines[-1])
        self.bridge.last_rx = time.monotonic() - 4
        status.poll()
        self.assertTrue(lines[-1].endswith("Keine Verbindung"))
        status.poll()
        self.assertEqual(len(lines), 3)
        self.bridge._heartbeat(heartbeat(2))
        status.poll()
        self.assertIn("Verbunden", lines[-1])
        self.assertIn("noch nicht gemeldet", lines[-1])
        self.assertEqual(len(lines), 4)

    def test_console_incompatible_is_not_success(self):
        packet = bytearray(heartbeat())
        packet[:3] = bytes((0, 1, 4))
        self.bridge._heartbeat(packet)
        lines = []
        MonitorConsoleStatus(self.bridge, lines.append).poll()
        self.assertIn("Inkompatible Luna-Version", lines[0])
        self.assertNotIn("Verbunden", lines[0])

    def test_explicit_release_compatibility(self):
        for version, supported in [((0, 1, 1), True), ((0, 1, 3), True),
                                   ((0, 1, 2), False), ((0, 1, 4), False)]:
            with self.subTest(version=version):
                packet = bytearray(heartbeat())
                packet[:3] = bytes(version)
                self.bridge._heartbeat(packet)
                self.assertEqual(self.bridge.compatible, supported)
                self.assertEqual(self.bridge.state["connection"]["state"],
                                 "online" if supported else "incompatible")

    def test_mcxa156_hardware_snapshot(self):
        name = b"NXP MCXA156 / Cortex-M33"
        uid = bytes(range(1, 17))
        payload = (struct.pack("<HBBBIIB", 7, 2, 1, 1, 42, 0, len(name)) + name +
                   bytes([len(uid)]) + uid + struct.pack("<IIIB", 96000000, 120*1024, 1024*1024, 1))
        self.bridge._mcu(payload)
        mcu = self.bridge.diagnostic_snapshot()["data"]["mcu"]
        self.assertEqual(mcu["serial_number"], uid.hex().upper())
        self.assertEqual(mcu["cpu_hz"], 96000000)
        self.assertEqual(mcu["ram_bytes"], 120*1024)
        self.assertTrue(mcu["local_watchdog_armed"])
        for invalid in (payload[:-1], payload + b"x"):
            with self.assertRaises(ValueError): self.bridge._mcu(invalid)

    def test_mcu_watchdog_snapshot(self):
        name = b"mimx8mm6"
        payload = struct.pack("<HBBBII B", 7, 1, 2, 0, 12, 3, len(name)) + name
        self.bridge._mcu(payload)
        snap = self.bridge.diagnostic_snapshot()
        self.assertEqual(snap["data"]["mcu"]["recovery"], "host_supervised")
        self.assertFalse(snap["data"]["mcu"]["local_watchdog_armed"])
        self.assertEqual(snap["data"]["mcu"]["feeds"], 12)
        self.bridge.records["mcu"]["received_monotonic"] -= 7
        self.assertTrue(self.bridge.diagnostic_snapshot()["records"]["mcu"]["stale"])
        with self.assertRaises(ValueError):
            self.bridge._mcu(payload[:-1])
        self.bridge._heartbeat(heartbeat(2, 0))
        self.assertNotIn("mcu", self.bridge.diagnostic_snapshot()["data"])

    def setUp(self):
        self.bridge = MonitorBridge(None, "/unused", 115200)
        self.bridge._heartbeat(heartbeat())

    def test_word_clock_simulation_commands_and_status(self):
        self.bridge._heartbeat(heartbeat(2, application_id=l260010.APPLICATION_ID))
        body = {"target_session": 2, "generation": self.bridge.target_generation, "minute": 720}
        with self.assertRaises(RuntimeError):
            self.bridge.word_clock_command(body)
        self.bridge.state["manifest"] = [{"id": l260010.PROCESS_ID, "capabilities": 3}]
        with self.assertRaises(ValueError):
            self.bridge.word_clock_command(dict(body, minute=1440))
        with self.assertRaises(RuntimeError):
            self.bridge.word_clock_command(dict(body, target_session=1))
        for minute, wire_minute in ((720, 720), (None, 0xFFFF)):
            command = self.bridge.word_clock_command(dict(body, minute=minute))
            wire = io.BytesIO()
            self.bridge._drain_commands(wire)
            self.assertTrue(command.completed.is_set())
            packet, = Parser().feed(wire.getvalue())
            self.assertEqual((packet.process, packet.sub_id), (l260010.PROCESS_ID, 3))
            self.assertEqual(struct.unpack("<IIH", packet.payload), (2, self.bridge.host_session, wire_minute))
            self.bridge._accept(Frame(l260010.PROCESS_ID, 1, 0, bytes(450)))
            self.bridge._accept(Frame(l260010.PROCESS_ID, 4, 1, struct.pack("<H", wire_minute)))
            state = self.bridge.word_clock_snapshot()["data"]
            self.assertTrue(state["simulation_supported"])
            self.assertEqual(state["simulation_minute"], minute)
        self.bridge._heartbeat(heartbeat(3, application_id=l260010.APPLICATION_ID))
        self.assertFalse(self.bridge.word_clock_snapshot()["data"]["simulation_supported"])

    def test_word_clock_led_test_commands_and_mode_exclusion(self):
        self.bridge._heartbeat(heartbeat(2, application_id=l260010.APPLICATION_ID))
        self.bridge.state["manifest"] = [{"id": l260010.PROCESS_ID, "capabilities": 3}]
        body = {"target_session": 2, "generation": self.bridge.target_generation}
        with self.assertRaises(RuntimeError):
            self.bridge.word_clock_command(dict(body, enabled=True), led_test=True)
        self.bridge._accept(Frame(l260010.PROCESS_ID, 1, 0, bytes(450)))
        self.bridge._accept(Frame(l260010.PROCESS_ID, 6, 1, b"\x00"))
        self.bridge._accept(Frame(l260010.PROCESS_ID, 4, 2, struct.pack("<H", 720)))
        with self.assertRaises(RuntimeError):
            self.bridge.word_clock_command(dict(body, enabled=True), led_test=True)
        self.bridge._accept(Frame(l260010.PROCESS_ID, 4, 3, b"\xff\xff"))
        for enabled, phase in ((True, 5), (False, 0)):
            command = self.bridge.word_clock_command(dict(body, enabled=enabled), led_test=True)
            wire = io.BytesIO()
            self.bridge._drain_commands(wire)
            self.assertTrue(command.completed.is_set())
            packet, = Parser().feed(wire.getvalue())
            self.assertEqual((packet.process, packet.sub_id), (l260010.PROCESS_ID, 5))
            self.assertEqual(struct.unpack("<IIB", packet.payload), (2, self.bridge.host_session, enabled))
            self.bridge._accept(Frame(l260010.PROCESS_ID, 6, 4, bytes([phase])))
            self.assertEqual(self.bridge.word_clock_snapshot()["data"]["led_test_phase"], phase)
            if phase:
                with self.assertRaises(RuntimeError):
                    self.bridge.word_clock_command(dict(body, minute=720))
        for phase in (6, 7, 8):
            self.bridge._accept(Frame(l260010.PROCESS_ID, 6, 5, bytes([phase])))
            self.assertEqual(self.bridge.word_clock_snapshot()["data"]["led_test_phase"], phase)
            with self.assertRaisesRegex(RuntimeError, "commissioning"):
                self.bridge.word_clock_command(dict(body, enabled=True), led_test=True)
            with self.assertRaisesRegex(RuntimeError, "commissioning"):
                self.bridge.word_clock_command(dict(body, mode="fire"), control=True)
        self.bridge._heartbeat(heartbeat(3, application_id=l260010.APPLICATION_ID))
        self.assertIsNone(self.bridge.word_clock_snapshot()["data"]["led_test_phase"])

    def test_word_clock_preview_and_return_from_test(self):
        self.bridge._heartbeat(heartbeat(2, application_id=l260010.APPLICATION_ID))
        self.bridge.state["manifest"] = [{"id": l260010.PROCESS_ID, "capabilities": 3}]
        body = {"target_session": 2, "generation": self.bridge.target_generation, "mode": "clock"}
        def accept(sub, payload):
            self.bridge._accept(Frame(l260010.PROCESS_ID, sub, 0, payload))
        accept(1, bytes(450))
        accept(4, b"\xff\xff")
        accept(6, bytes([5]))
        with self.assertRaises(RuntimeError):
            self.bridge.word_clock_command(body, control=True)
        accept(8, bytes([0, 0, 255]))
        for mode, value in (("summer-rain", 1), ("fade", 2), ("fire", 3), ("blocks", 4), ("digital-rain", 5), ("battle", 6), ("rainbow-wave", 7), ("clock", 0)):
            command = self.bridge.word_clock_command(dict(body, mode=mode), control=True)
            wire = io.BytesIO()
            self.bridge._drain_commands(wire)
            self.assertIsNone(command.error)
            packet, = Parser().feed(wire.getvalue())
            self.assertEqual((packet.process, packet.sub_id), (l260010.PROCESS_ID, 7))
            self.assertEqual(struct.unpack("<IIB", packet.payload), (2, self.bridge.host_session, value))
        for mode in ("unknown", 0, True, None, []):
            with self.assertRaises(ValueError):
                self.bridge.word_clock_command(dict(body, mode=mode), control=True)
        for phase, name, second in [(1, "countdown", 55), (2, "transition", 0), (3, "ambient", 10)]:
            accept(8, bytes([1, phase, second]))
            self.assertEqual(self.bridge.word_clock_snapshot()["data"]["preview"],
                             {"animation": "summer-rain", "phase": name, "second": second})
        accept(8, bytes([3, 1, 55]))
        self.assertEqual(self.bridge.word_clock_snapshot()["data"]["preview"],
                         {"animation": "fire", "phase": "countdown", "second": 55})
        accept(8, bytes([4, 1, 55]))
        self.assertEqual(self.bridge.word_clock_snapshot()["data"]["preview"]["animation"], "blocks")
        accept(8, bytes([5, 2, 1]))
        self.assertEqual(self.bridge.word_clock_snapshot()["data"]["preview"]["animation"], "digital-rain")
        accept(8, bytes([6, 1, 55]))
        self.assertEqual(self.bridge.word_clock_snapshot()["data"]["preview"]["animation"], "battle")
        accept(8, bytes([7, 3, 10]))
        self.assertEqual(self.bridge.word_clock_snapshot()["data"]["preview"]["animation"], "rainbow-wave")
        for payload in [bytes([8, 1, 55]), bytes([1, 0, 55]), bytes([1, 2, 60])]:
            with self.assertRaises(ValueError):
                l260010.decode_preview(payload)
        self.bridge._heartbeat(heartbeat(3, application_id=l260010.APPLICATION_ID))
        self.assertIsNone(self.bridge.word_clock_snapshot()["data"]["preview"])

    def test_metadata_and_generation(self):
        self.bridge._health(bytes(132))
        self.bridge._runtime(bytes(82))
        before = self.bridge.diagnostic_snapshot()
        self.assertFalse(before["records"]["health"]["stale"])
        self.bridge.records["health"]["received_monotonic"] -= 7
        self.assertTrue(self.bridge.diagnostic_snapshot()["records"]["health"]["stale"])
        self.bridge._heartbeat(heartbeat(2, 0))
        after = self.bridge.diagnostic_snapshot()
        self.assertIsNone(after["data"]["health"])
        self.assertIsNone(after["data"]["runtime"])
        self.assertNotIn("health", after["records"])
        self.assertEqual(after["generation"], before["generation"] + 1)
        self.assertGreater(after["revision"], before["revision"])
        self.assertEqual(counter_deltas(before, after), {})

    def test_history_loss_and_counter_changes(self):
        self.bridge._health(bytes(132))
        before = self.bridge.diagnostic_snapshot()
        payload = bytearray(132)
        struct.pack_into("<I", payload, 22, 4)
        self.bridge._health(payload)
        self.assertEqual(counter_deltas(before, self.bridge.diagnostic_snapshot()), {"budget_overruns": 4})
        events = self.bridge.event_snapshot(0, 200)["data"]["records"]
        self.assertTrue(any(e["kind"] == "record_change" for e in events))
        for i in range(520):
            with self.bridge.lock:
                self.bridge._event_locked("test", {"i": i})
            self.bridge._log(str(i))
        history = self.bridge.event_snapshot(0, 200)["data"]
        self.assertGreater(history["lost"], 0)
        self.assertEqual(len(history["records"]), 200)
        self.assertEqual(self.bridge.log_snapshot(0, 200)["data"]["lost"], 320)
        self.assertTrue(self.bridge.event_snapshot(999999, 1)["data"]["cursor_ahead"])

    def test_snapshots_are_detached_and_reads_do_not_publish(self):
        before = self.bridge.diagnostic_snapshot()
        before["data"]["heartbeat"]["uptime_ms"] = 999
        after = self.bridge.diagnostic_snapshot()
        self.assertEqual(after["data"]["heartbeat"]["uptime_ms"], 100)
        self.assertEqual(before["revision"], after["revision"])
        self.assertEqual(before["event_cursor"], after["event_cursor"])
        self.assertTrue(self.bridge.commands.empty())

    def test_parallel_http_and_collector(self):
        web = Path(__file__).parents[2] / "scripts/luna/web/monitor.html"
        server = MonitorHTTPServer(("127.0.0.1", 0), _handler(self.bridge, web))
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        base = f"http://127.0.0.1:{server.server_port}"
        def get(path):
            with urllib.request.urlopen(base + path, timeout=2) as response:
                return response.read()
        try:
            with ThreadPoolExecutor(max_workers=4) as pool:
                results = list(pool.map(get, ["/", "/api/v1/diagnostics", "/api/v1/events",
                                               "/api/v1/health"] * 4))
            self.assertEqual(json.loads(results[1])["api_version"], 1)
            with contextlib.redirect_stdout(io.StringIO()) as output:
                code = run(base, 0.08, 0.02, 1)
            records = [json.loads(line) for line in output.getvalue().splitlines()]
            self.assertEqual(code, 0)
            self.assertEqual(records[-1]["type"], "summary")
            self.assertGreater(records[-1]["samples"], 0)
            self.assertTrue(self.bridge.commands.empty())
        finally:
            server.shutdown()
            server.server_close()
            thread.join()

    def test_word_clock_tab_uses_heartbeat_without_project_process(self):
        web = Path(__file__).parents[2] / "scripts/luna/web/monitor.html"
        server = MonitorHTTPServer(("127.0.0.1", 0), _handler(self.bridge, web))
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        base = f"http://127.0.0.1:{server.server_port}"

        def get(path):
            with urllib.request.urlopen(base + path, timeout=2) as response:
                return response.read()

        try:
            self.assertEqual(json.loads(get("/api/v1/tabs"))["data"], [])
            self.bridge._heartbeat(heartbeat(2, application_id=l260010.APPLICATION_ID))
            self.assertFalse(self.bridge.state["manifest"])
            self.assertEqual(json.loads(get("/api/v1/tabs"))["data"], [l260010.TAB])
            self.assertTrue(l260010.TAB["open_on_connect"])
            page = get(l260010.TAB["page"]).decode()
            self.assertIn('aria-label="Buchstabenmatrix"', page)
            self.assertIn('value="blocks"', page)
            self.assertIn('value="digital-rain"', page)
            self.assertIn('value="battle"', page)
            self.assertIn('value="rainbow-wave"', page)
            bridge_id = json.loads(get("/api/v1/diagnostics"))["bridge_id"]
            self.assertEqual(bridge_id, self.bridge.host_session)
            module = get(f"/projects/l260010.js?bridge={bridge_id}")
            self.assertEqual(module, get("/projects/l260010.js"))
            self.assertIn(b"export function mount", module)
            self.assertIn("Start · Rainbow Wave".encode(), module)
            blank = json.loads(get("/api/v1/word-clock"))["data"]
            self.assertEqual(len(blank["matrix"]), 15)
            self.assertTrue(all(len(row) == 15 for row in blank["matrix"]))
            self.assertEqual(blank["matrix"][7], " " * 15)
            self.assertIsNone(blank["colors"])
            payload = struct.pack("<225H", 0xF800, 0x07E0, 0x001F, *([0] * 222))
            self.bridge._accept(Frame(l260010.PROCESS_ID, 1, 0, payload))
            colors = json.loads(get("/api/v1/word-clock"))["data"]["colors"]
            self.assertEqual(colors, ["#ff0000", "#00ff00", "#0000ff"] + ["#000000"] * 222)
            self.bridge.word_clock_received -= 4
            self.assertIsNone(json.loads(get("/api/v1/word-clock"))["data"]["colors"])
            self.bridge._heartbeat(heartbeat(3, application_id=0xFFFFFFFF))
            self.assertEqual(json.loads(get("/api/v1/tabs"))["data"], [])
        finally:
            server.shutdown()
            server.server_close()
            thread.join()

    def test_stale_connection(self):
        self.bridge.last_rx = time.monotonic() - 4
        snapshot = self.bridge.diagnostic_snapshot()
        self.assertEqual(snapshot["connection"]["state"], "stale")
        self.assertTrue(snapshot["records"]["heartbeat"]["stale"])

    def test_bad_arguments(self):
        with self.assertRaises(ValueError):
            run("http://unused", float("nan"), 1, 1)

    def test_generic_target_metadata(self):
        frame = bytearray(heartbeat())
        struct.pack_into("<I", frame, 3, 123)
        self.bridge._heartbeat(frame)
        self.assertTrue(self.bridge.compatible)
        self.assertFalse(self.bridge.project_supported())
        data = bytes([0, 0, 1, 3]) + b"1.2" + bytes([5]) + b"4.4.1" + struct.pack("<HHH", 10, 0, 65535)
        self.bridge._metadata(data)
        meta = self.bridge.diagnostic_snapshot()["data"]["metadata"]
        self.assertEqual(meta["zephyr_version"], "4.4.1")
        self.assertEqual(meta["resources"], {"uart": 10, "i2c": 0, "can": None})
        self.bridge._heartbeat(heartbeat(3, 0))
        self.assertNotIn("metadata", self.bridge.diagnostic_snapshot()["data"])

    def test_timing_colours(self):
        self.bridge._health(bytes(132))
        self.assertEqual(self.bridge.diagnostic_snapshot()["timing_status"]["level"], "unknown")
        self.bridge._health(bytes(132))
        self.assertEqual(self.bridge.diagnostic_snapshot()["timing_status"]["level"], "green")
        payload = bytearray(132)
        struct.pack_into("<I", payload, 22, 1)
        self.bridge._health(payload)
        self.assertEqual(self.bridge.diagnostic_snapshot()["timing_status"]["level"], "yellow")
        struct.pack_into("<I", payload, 111, 1)
        struct.pack_into("<I", payload, 115, 1)
        self.bridge._health(payload)
        self.assertEqual(self.bridge.diagnostic_snapshot()["timing_status"]["level"], "orange")
        struct.pack_into("<I", payload, 124, 1)
        self.bridge._health(payload)
        self.assertEqual(self.bridge.diagnostic_snapshot()["timing_status"]["level"], "red")

    def test_can_recovery_extension_and_legacy(self):
        payload = bytearray(56)
        struct.pack_into("<BBBBIIII", payload, 0, 2, 0, 10, 3, 100, 0, 5, 2)
        payload[20:24] = bytes([1, 2, 128, 4])
        struct.pack_into("<IIIIIiIi", payload, 24, 250, 260, 7, 1, 80, -100, 32, -110)
        self.bridge._can(payload)
        item = self.bridge.snapshot()["data"]["can_buses"]["2"]
        self.assertEqual(item["recovery_count"], 7)
        self.assertEqual(item["last_tx_error"], -100)
        self.assertEqual(item["last_recovery_error"], -110)
        self.assertTrue(item["tx_pending"])
        self.assertEqual(item["recovery_tx_counter"], 128)
        self.bridge._can(payload[:20])
        self.assertNotIn("tx_pending", self.bridge.snapshot()["data"]["can_buses"]["2"])


if __name__ == "__main__":
    unittest.main()
