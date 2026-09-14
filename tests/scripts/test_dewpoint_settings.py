"""EEPROM command/observation API regressions. SPDX-License-Identifier: Apache-2.0"""
import json
import struct
import threading
import unittest
from unittest.mock import patch
import urllib.error
import urllib.request
from pathlib import Path
from scripts.luna.commands.monitor import MonitorBridge, MonitorHTTPServer, _handler
from scripts.luna.monitor_protocol import Parser
from tests.scripts.test_monitor_api import heartbeat
from tests.scripts.test_monitor_web import SerialModule, SerialPort


class DewpointTest(unittest.TestCase):
    def test_metadata_retries_after_lost_startup_requests(self):
        self.bridge.state['manifest'] = []
        bridge = self.bridge
        class LostReplyPort(SerialPort):
            in_waiting = 0
            clock = 100.0
            def read(self, size):
                self.clock += 1.0
                if self.clock >= 107.0:
                    bridge.stop_event.set()
                return b''
        port = LostReplyPort()
        with patch('scripts.luna.commands.monitor.time.monotonic', side_effect=lambda: port.clock):
            bridge._serial_loop(port)
        frames = [Parser().feed(raw)[0] for raw in port.writes]
        for sub in (2, 4):
            self.assertGreaterEqual(sum(f.process == 0 and f.sub_id == sub for f in frames), 3)

    def setUp(self):
        self.bridge = MonitorBridge(SerialModule, '/unused', 115200)
        self.bridge._heartbeat(heartbeat())
        self.bridge.state['manifest'] = [{'id': 128, 'capabilities': 0x47}]

    def test_validation_capability_and_wire(self):
        for value in (29, 501, -1, True, False, 140.0, '140', None):
            with self.subTest(value=value), self.assertRaises(ValueError):
                self.bridge.enqueue(0x14, 0, temperature=value)
        for value in (30, 140, 500):
            command = self.bridge.enqueue(0x14, 0, temperature=value)
            port = SerialPort()
            self.bridge._drain_commands(port)
            frames = [Parser().feed(raw)[0] for raw in port.writes]
            self.assertEqual(frames[0].payload, struct.pack('<h', value))
            self.assertEqual(frames[0].sub_id, 0x14)
            self.assertEqual((frames[1].sub_id, frames[1].payload), (6, b''))
            self.assertTrue(command.completed.is_set())
            self.assertIsNone(self.bridge.state['settings'])  # transmitted is NOT persisted
        self.bridge.state['manifest'][0]['capabilities'] = 7
        with self.assertRaises(RuntimeError):
            self.bridge.enqueue(0x14, 0, temperature=140)

    def test_snapshot_errors_freshness_and_reboot(self):
        data = struct.pack('<BBhIHiIII', 1, 3, 140, 99, 42, 0, 2, 0, 6500)
        self.bridge._settings(data)
        snapshot = self.bridge.diagnostic_snapshot()
        self.assertTrue(snapshot['data']['settings']['persisted'])
        self.assertEqual(snapshot['data']['settings']['command_sequence'], 42)
        self.bridge.records['settings']['received_monotonic'] -= 7
        self.assertTrue(self.bridge.diagnostic_snapshot()['records']['settings']['stale'])
        self.bridge._settings(struct.pack('<BBhIHiIII', 1, 2, 140, 99, 43, -5, 3, 1, 8000))
        self.assertFalse(self.bridge.state['settings']['persisted'])
        self.assertEqual(self.bridge.state['settings']['temperature_c'], 140)
        self.assertEqual(self.bridge.state['settings']['last_error'], -5)
        with self.assertRaises(ValueError):
            self.bridge._settings(data[:-1])
        self.bridge._heartbeat(heartbeat(2, 0))
        self.assertIsNone(self.bridge.state['settings'])
        self.assertNotIn('settings', self.bridge.records)

    def test_command_binds_target_generation(self):
        command = self.bridge.enqueue(0x14, 0, temperature=180)
        self.bridge.target_generation += 1
        port = SerialPort()
        self.bridge._drain_commands(port)
        self.assertTrue(command.completed.is_set())
        self.assertIsNotNone(command.error)
        self.assertEqual(port.writes, [])

    def test_http_background_api(self):
        web = Path(__file__).parents[2] / 'scripts/luna/web/monitor.html'
        server = MonitorHTTPServer(('127.0.0.1', 0), _handler(self.bridge, web))
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        stopped = threading.Event()
        port = SerialPort()
        def actor():
            while not stopped.wait(.01):
                self.bridge._drain_commands(port)
        worker = threading.Thread(target=actor, daemon=True)
        worker.start()
        base = f'http://127.0.0.1:{server.server_port}'
        url = base + '/api/v1/processes/128/objects/settings'
        try:
            for value in (29, 501, True, '140', 140.5):
                request = urllib.request.Request(url + '/commands/dewpoint',
                    data=json.dumps({'temperature_c': value}).encode(), method='POST')
                with self.assertRaises(urllib.error.HTTPError) as error:
                    urllib.request.urlopen(request)
                self.assertEqual(error.exception.code, 400)
                error.exception.close()
            request = urllib.request.Request(url + '/commands/dewpoint',
                data=b'{"temperature_c":180}', method='POST')
            with urllib.request.urlopen(request) as response:
                self.assertEqual(response.status, 202)
                result = json.load(response)
            with urllib.request.urlopen(url) as response:
                self.assertIsNone(json.load(response)['data'])
            self.bridge._settings(struct.pack('<BBhIHiIII', 1, 3, 180,
                result['bridge_id'], result['sequence'], 0, 1, 0, 6000))
            with urllib.request.urlopen(url) as response:
                snapshot = json.load(response)
            self.assertTrue(snapshot['data']['persisted'])
            self.assertFalse(snapshot['records']['settings']['stale'])
            self.assertEqual(snapshot['generation'], result['generation'])
            with urllib.request.urlopen(base + '/api/v1/processes/128') as response:
                self.assertEqual(json.load(response)['data']['settings']['temperature_c'], 180)
        finally:
            stopped.set(); worker.join(); server.shutdown(); server.server_close(); thread.join()

if __name__ == '__main__':
    unittest.main()
