# SPDX-License-Identifier: Apache-2.0
import base64
import binascii
import struct
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch
import cbor2
from scripts.luna.firmware_update import SmpClient, serial_frames, transfer


class FakePort:
    def __init__(self, response):
        self.lines = list(response)
        self.writes = []
    def write(self, data):
        self.writes.append(data)
        return len(data)
    def read_until(self, *args):
        return self.lines.pop(0) if self.lines else b''


class UpdateTests(unittest.TestCase):
    def test_cli_resolves_workspace_paths(self):
        from scripts.luna.cli import _run_update
        arguments = SimpleNamespace(port='/dev/test', image='build/app.bin',
            public_key='luna-plc/key.pem', expert=False, apply=False)
        context = SimpleNamespace(workspace=Path('/workspace'))
        with patch('scripts.luna.firmware_update.main', return_value=0) as run:
            self.assertEqual(_run_update(arguments, None, context, None), 0)
            run.assert_called_once_with(['/dev/test', '/workspace/build/app.bin',
                '--public-key', '/workspace/luna-plc/key.pem'])

    def test_serial_framing(self):
        for length in (8, 59, 60, 61, 1024):
            packet = bytes(i % 256 for i in range(length))
            frames = serial_frames(packet)
            self.assertEqual(frames[0][:2], b'\x06\x09')
            self.assertTrue(all(f.startswith(b'\x04\x14') for f in frames[1:]))
            self.assertTrue(all(len(f) <= 128 for f in frames))
            raw = b''.join(base64.b64decode(f[2:-1]) for f in frames)
            self.assertEqual(struct.unpack_from('>H',raw)[0], length+2)
            self.assertEqual(raw[2:-2], packet)
            self.assertEqual(binascii.crc_hqx(raw[2:],0), 0)

    def client(self, obj, seq=0):
        body = cbor2.dumps(obj)
        packet = struct.pack('>BBHHBB',9,0,len(body),64,seq,0)+body
        client = SmpClient.__new__(SmpClient)
        client.sequence=0; client.timeout=0.01; client.port=FakePort(serial_frames(packet))
        return client

    def test_response(self):
        client=self.client({'status':'x'*500})
        self.assertEqual(client.request(64,0),{'status':'x'*500})

    def test_slow_partial_lines_survive_read_timeouts(self):
        client = self.client({'status': 'x'*500})
        client.timeout = 1
        client.port.lines = [part for line in client.port.lines
                             for part in (line[:1], b'', line[1:7], b'', line[7:])]
        self.assertEqual(client.request(64, 0), {'status': 'x'*500})

    def test_unterminated_line_is_bounded(self):
        client = self.client({})
        client.port.lines = [b'x'*64, b'x'*64]
        with self.assertRaisesRegex(ValueError, 'oversize_smp_line'):
            client.request(64, 0)

    def test_error_and_sequence(self):
        with self.assertRaises(RuntimeError): self.client({'rc':8}).request(64,0)
        with self.assertRaises(ValueError): self.client({},seq=1).request(64,0)

    def test_bounds(self):
        for packet in (b'',bytes(1025)):
            with self.assertRaises(ValueError): serial_frames(packet)

    def test_invalid_image_never_opens_port(self):
        with patch('scripts.luna.firmware_update.SmpClient') as client:
            with self.assertRaises(ValueError): transfer('unused',b'bad',b'bad',{})
            client.assert_not_called()


if __name__ == '__main__': unittest.main()
