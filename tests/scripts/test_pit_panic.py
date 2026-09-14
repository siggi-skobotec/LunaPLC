# SPDX-License-Identifier: Apache-2.0
import struct
import unittest
from scripts.luna.monitor_protocol import Parser, encode, decode_panic, decode_pit

class PanicTest(unittest.TestCase):
    def test_panic_after_abandoned_maximum_frame(self):
        payload = bytearray(180)
        struct.pack_into("<I", payload, 0, 1)
        parser = Parser()
        abandoned = encode(1, 1, 123, bytes(512))[:8]
        frames = parser.feed(abandoned + bytes(522) + encode(0, 10, 0, payload))
        self.assertEqual(len(frames), 1)
        self.assertEqual(frames[0].sub_id, 10)
        self.assertEqual(parser.crc_errors, 1)

    def test_panic_fragmented_without_handshake(self):
        payload = bytearray(180)
        struct.pack_into("<7I", payload, 0, 1, 1, 0, 4, 0xdead, 0xffffffff, 7)
        payload[148:153] = b"build"
        wire = encode(0, 10, 0, payload)
        parser = Parser()
        decoded = []
        for byte in b"old partial text" + wire:
            decoded.extend(parser.feed(bytes([byte])))
        self.assertEqual(len(decoded), 1)
        record = decode_panic(decoded[0].payload)
        self.assertEqual(record["param1"], -1)
        self.assertEqual(record["luna_code"], 0xdead)
        self.assertEqual(record["build"], "build")

    def test_pit_units_and_corrupt_panic(self):
        payload = bytearray(160)
        struct.pack_into("<7I", payload, 132, 10000, 2, 32000, 1600, 0, 2000, 160000000)
        values = decode_pit(payload)
        self.assertEqual(values["pit_max_gap_us"], 200)
        self.assertEqual(values["pit_max_us"], 10)
        wire = bytearray(encode(0, 10, 0, bytes(180)))
        wire[-1] ^= 1
        parser = Parser()
        self.assertEqual(parser.feed(wire), [])
        self.assertEqual(parser.crc_errors, 1)

    def test_bounded_panic_extension(self):
        payload = bytearray(180)
        struct.pack_into("<I", payload, 0, 1)
        payload.extend(struct.pack("<5I", 0x1235, 1, 0, 2, 3))
        payload.extend(struct.pack("<17I", 1, *range(16)))
        payload.extend(struct.pack("<4I", 1, 112, 50000, 320))
        record = decode_panic(payload)
        self.assertEqual(record["source_pc"], 0x1235)
        self.assertEqual(record["uarts"][0]["rx_overruns"], 2)
        self.assertEqual(record["irqs"][0]["vector"], 112)
        with self.assertRaises(ValueError):
            decode_panic(payload[:-1])
        struct.pack_into("<I", payload, 184, 17)
        with self.assertRaises(ValueError):
            decode_panic(payload)
