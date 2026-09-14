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

from scripts.luna.commands.monitor import MonitorBridge, MonitorHTTPServer, _handler, L260009_APPLICATION_ID
from scripts.luna.monitor_http_test import counter_deltas, run


def heartbeat(session=1, uptime=100):
    return struct.pack("<BBBIIQHHIIIHIHB", 0, 1, 1, L260009_APPLICATION_ID,
                       session, uptime, 0, 0, 0, 0, 0, 0, 0, 0, 1)


class DiagnosticTest(unittest.TestCase):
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
