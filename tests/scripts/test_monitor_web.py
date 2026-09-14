"""Host tests for the compact Luna Monitor bridge."""

from __future__ import annotations

import json
import struct
import threading
import unittest
import urllib.error
import urllib.request
from http.server import ThreadingHTTPServer
from pathlib import Path

from scripts.luna.commands.monitor import (
    L260009_APPLICATION_ID,
    MonitorBridge,
    _handler,
)
from scripts.luna.monitor_protocol import Parser, encode


class SerialModule:
    class SerialException(Exception):
        pass


class SerialPort:
    def __init__(self) -> None:
        self.writes: list[bytes] = []

    def write(self, data: bytes) -> None:
        self.writes.append(data)


class MonitorWebTest(unittest.TestCase):
    def setUp(self) -> None:
        self.bridge = MonitorBridge(SerialModule, "/dev/null", 115200)
        self.bridge.application_id = L260009_APPLICATION_ID

    def test_button_handler_avoids_native_command_property(self):
        page = (Path(__file__).parents[2] / "scripts/luna/web/l260009.js").read_text()
        self.assertIn('data-command=', page)
        self.assertIn("root.addEventListener('click',click)", page)
        self.assertNotIn('onclick=', page)
        self.assertIn('<button type="button"', page)

    def test_single_scroll_document(self):
        web = Path(__file__).parents[2] / "scripts/luna/web"
        shell = (web / "monitor.html").read_text()
        project = (web / "l260009.html").read_text()
        self.assertNotIn('<iframe', shell)
        self.assertIn("attachShadow", shell)
        self.assertIn('scrollbar-gutter:stable', shell)
        self.assertGreater(project.index('can_discovery_recovery'), project.index('can_controllers'))

    def test_translation_catalogs(self):
        import re
        web = Path(__file__).parents[2] / "scripts/luna/web"
        catalogs = {code: json.loads((web / "locales" / (code + ".json")).read_text())
                    for code in ("de", "en")}
        self.assertEqual(catalogs["de"].keys(), catalogs["en"].keys())
        for key, value in catalogs["en"].items():
            self.assertTrue(value)
            self.assertTrue(catalogs["de"][key])
            self.assertEqual(sorted(re.findall(r"\{\w+\}", value)),
                             sorted(re.findall(r"\{\w+\}", catalogs["de"][key])), key)
        for filename in ("monitor.html", "l260007.html", "l260009.html", "l260007.js", "l260009.js"):
            source = (web / filename).read_text()
            keys = re.findall(r'data-i18n(?:-title|-aria-label)?="([^"]+)"', source)
            keys += re.findall(r'tr\("([^"]+)"', source)
            for key in keys:
                self.assertIn(key, catalogs["en"], (filename, key))

    def test_binary_panic_preserved_without_handshake(self):
        payload = bytearray(180)
        struct.pack_into("<I", payload, 0, 1)
        payload[148:152] = b"test"
        self.bridge._accept(Parser().feed(encode(0, 10, 0, payload))[0])
        snapshot = self.bridge.snapshot()
        self.assertEqual(snapshot["connection"]["state"], "panic")
        self.assertEqual(snapshot["data"]["panic"]["build"], "test")
        self.assertFalse(self.bridge.compatible)
        with self.assertRaises(RuntimeError):
            self.bridge.enqueue(0x10, 7)

    def test_fragmented_protocol_and_sensor_decode(self) -> None:
        self.bridge.compatible = True
        raw = encode(0x80, 0x01, 7, struct.pack(
            "<BBHhhhHHIB", 7, 2, 0x14B, 123, 45, 678, 40, 20, 99, 0xE4))
        parser = Parser()
        frames = parser.feed(raw[:5]) + parser.feed(raw[5:])
        self.assertEqual(len(frames), 1)
        self.bridge._accept(frames[0])
        sensor = self.bridge.snapshot()["data"]["sensors"]["7"]
        self.assertTrue(sensor["powered"])
        self.assertTrue(sensor["dewpoint_override"])
        self.assertFalse(sensor["values_valid"])
        self.assertTrue(sensor["temperature_valid"])
        self.assertEqual(sensor["temperature_c"], 12.3)
        self.assertEqual(sensor["report_states"], {
            "power": 0, "heater_temperature": 1, "nox": 2, "oxygen": 3})

    def test_command_requires_compatible_manifest(self) -> None:
        with self.assertRaises(RuntimeError):
            self.bridge.enqueue(0x10, 7)
        with self.bridge.lock:
            self.bridge.state["connection"] = {"state": "online", "reason": "test"}
            self.bridge.state["manifest"] = [{"id": 0x80, "capabilities": 7}]
        self.bridge.compatible = True
        command = self.bridge.enqueue(0x10, 7)
        serial_port = SerialPort()
        self.bridge._drain_commands(serial_port)
        self.assertTrue(command.completed.is_set())
        frames = [Parser().feed(raw)[0] for raw in serial_port.writes]
        self.assertEqual((frames[0].process, frames[0].sub_id, frames[0].payload),
                         (0x80, 0x10, b"\x07"))
        self.assertEqual((frames[1].sub_id, frames[1].payload), (0x02, b"\x07"))

    def test_dewpoint_override_command_uses_drw_sub_id(self) -> None:
        with self.bridge.lock:
            self.bridge.state["connection"] = {"state": "online", "reason": "test"}
            self.bridge.state["manifest"] = [{"id": 0x80, "capabilities": 7}]
        self.bridge.compatible = True
        command = self.bridge.enqueue(0x12, 9)
        serial_port = SerialPort()
        self.bridge._drain_commands(serial_port)
        self.assertTrue(command.completed.is_set())
        frames = [Parser().feed(raw)[0] for raw in serial_port.writes]
        self.assertEqual((frames[0].process, frames[0].sub_id, frames[0].payload),
                         (0x80, 0x12, b"\x09"))

    def test_extended_recovery_counters_decode(self) -> None:
        health = bytearray(132)
        struct.pack_into("<II", health, 124, 17, 5)
        self.bridge._health(bytes(health))
        decoded_health = self.bridge.snapshot("health")["data"]
        self.assertEqual(decoded_health["third_main_frame_tasks"], 17)
        self.assertEqual(decoded_health["fourth_main_frame_tasks"], 5)

        runtime = bytearray(82)
        struct.pack_into("<I", runtime, 3, 160_000_000)
        struct.pack_into("<II", runtime, 74, 19, 7)
        self.bridge._runtime(bytes(runtime))
        decoded_runtime = self.bridge.snapshot("runtime")["data"]
        self.assertEqual(decoded_runtime["third_main_frame_tasks"], 19)
        self.assertEqual(decoded_runtime["fourth_main_frame_tasks"], 7)

    def test_http_state_and_invalid_command(self) -> None:
        web_file = Path(__file__).parents[2] / "scripts/luna/web/monitor.html"
        server = ThreadingHTTPServer(("127.0.0.1", 0), _handler(self.bridge, web_file))
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        base = f"http://127.0.0.1:{server.server_address[1]}"
        try:
            for asset, mime in (("/i18n.js", "text/javascript"),
                                ("/locales/de.json", "application/json"),
                                ("/locales/en.json", "application/json")):
                with urllib.request.urlopen(base + asset) as response:
                    self.assertEqual(response.status, 200)
                    self.assertIn(mime, response.headers["Content-Type"])
            with urllib.request.urlopen(base + "/api/v1/system") as response:
                self.assertEqual(json.load(response)["api_version"], 1)
            with urllib.request.urlopen(base + "/api/v1/processes/128/objects/7") as response:
                self.assertIsNone(json.load(response)["data"])
            request = urllib.request.Request(
                base + "/api/v1/processes/128/objects/7/commands/power",
                data=b'{"enabled":true}', headers={"Content-Type": "application/json"},
                method="POST")
            with self.assertRaises(urllib.error.HTTPError) as caught:
                urllib.request.urlopen(request)
            self.assertEqual(caught.exception.code, 409)
            caught.exception.close()
        finally:
            server.shutdown()
            server.server_close()
            thread.join()

    def test_expected_application_id_matches_wire_identity(self) -> None:
        self.assertEqual(L260009_APPLICATION_ID, 0x26000911)


if __name__ == "__main__":
    unittest.main()
