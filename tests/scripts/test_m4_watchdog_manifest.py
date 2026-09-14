"""Watchdog manifest rejects wrong architecture/addresses and binds one symbol.
SPDX-License-Identifier: Apache-2.0
"""
import struct
import unittest
from scripts.luna.m4_watchdog_manifest import mailbox_address


def elf(value=0x20001234, size=48):
    data = bytearray(512)
    data[:7] = b'\x7fELF\x01\x01\x01'
    struct.pack_into('<H', data, 18, 40)
    struct.pack_into('<I', data, 32, 64)
    struct.pack_into('<HH', data, 46, 40, 3)
    # null section, symbol table, string table
    struct.pack_into('<10I', data, 104, 0, 2, 0, 0, 256, 16, 2, 0, 4, 16)
    names = b'\0luna_supervision_mailbox_v1\0'
    struct.pack_into('<10I', data, 144, 0, 3, 0, 0, 300, len(names), 0, 0, 1, 0)
    data[300:300+len(names)] = names
    struct.pack_into('<IIIBBH', data, 256, 1, value, size, 0x11, 0, 1)
    return bytes(data)


class ManifestTest(unittest.TestCase):
    def test_address(self):
        self.assertEqual(mailbox_address(elf()), 0x801234)

    def test_reject(self):
        for data in (b'', elf()[:100], elf(0x20001235), elf(0x1ffe0000),
                     elf(0x2001fff0), elf(size=44), elf().replace(b'mailbox_v1', b'mailbox_v2')):
            with self.subTest(data=data[:8]):
                with self.assertRaises(ValueError):
                    mailbox_address(data)


if __name__ == '__main__':
    unittest.main()
