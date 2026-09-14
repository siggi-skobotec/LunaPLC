#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Print root-owned supervisor environment for an exact M4 ELF (no writes).

Usage: python3 scripts/luna/m4_watchdog_manifest.py ELF --installed /usr/lib/firmware/...
Output is installed alongside that ELF; regenerate after every relink.
"""
import argparse
import hashlib
import shlex
import struct


def mailbox_address(data, symbol=b'luna_supervision_mailbox_v1', expected_size=48):
    if len(data) < 52 or data[:7] != b'\x7fELF\x01\x01\x01':
        raise ValueError('expected little-endian ELF32')
    if struct.unpack_from('<H', data, 18)[0] != 40:
        raise ValueError('expected ARM ELF')
    shoff = struct.unpack_from('<I', data, 32)[0]
    entsize, count = struct.unpack_from('<HH', data, 46)
    if entsize != 40 or not count or shoff + count * entsize > len(data):
        raise ValueError('invalid section table')
    sections = [struct.unpack_from('<10I', data, shoff + i * 40) for i in range(count)]
    found = []
    for sec in sections:
        if sec[1] != 2:
            continue
        if sec[6] >= count or sec[9] != 16 or sec[5] % 16:
            raise ValueError('invalid symbol table')
        strings = sections[sec[6]]
        if sec[4] + sec[5] > len(data) or strings[4] + strings[5] > len(data):
            raise ValueError('truncated symbols')
        names = data[strings[4]:strings[4]+strings[5]]
        for offset in range(sec[4], sec[4]+sec[5], 16):
            name, value, size, info, _, index = struct.unpack_from('<IIIBBH', data, offset)
            if names[name:].split(b'\0', 1)[0] == symbol:
                if size != expected_size or info & 15 != 1 or not 0 < index < count:
                    raise ValueError('invalid mailbox symbol')
                if not 0x20000000 <= value <= 0x20020000-expected_size or value % 4:
                    raise ValueError('mailbox must be in M4 data TCM')
                found.append(value - 0x1f800000)
    if len(found) != 1:
        raise ValueError('expected exactly one supervision mailbox')
    return found[0]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--installed', required=True)
    p.add_argument('--remoteproc-name', required=True)
    args = p.parse_args()
    with open(args.elf, 'rb') as f:
        data = f.read()
    if not args.installed.startswith('/') or '\n' in args.installed:
        p.error('installed ELF must be an absolute single-line path')
    print('MAILBOX_PHYS=' + hex(mailbox_address(data)))
    print('FIRMWARE_SHA256=' + hashlib.sha256(data).hexdigest())
    print('FIRMWARE_PATH=' + shlex.quote(args.installed))
    print('REMOTEPROC_FIRMWARE=' + shlex.quote(args.remoteproc_name))


if __name__ == '__main__':
    main()
