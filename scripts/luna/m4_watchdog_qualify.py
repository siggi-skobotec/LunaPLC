#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Root-only target qualification. Never a runtime watchdog/feeder.

Requires exact installed ELF SHA/name and a qualification-only symbol to inject.
Production ELF has no fault symbol. --seconds samples do not feed any watchdog.
"""
import argparse
import hashlib
import json
import mmap
import os
from pathlib import Path
import shlex
import struct
import time
from m4_watchdog_manifest import mailbox_address

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--inject', choices=('fatal', 'freeze'))
p.add_argument('--seconds', type=int, default=3)
a = p.parse_args()
if not 0 <= a.seconds <= 300:
    p.error('seconds must be 0..300')
env = {}
for line in Path('/etc/luna/m4-watchdog.env').read_text().splitlines():
    if '=' in line and not line.startswith('#'):
        key, value = line.split('=', 1)
        env[key] = shlex.split(value)[0]
elf = Path(env['FIRMWARE_PATH']).read_bytes()
assert hashlib.sha256(elf).hexdigest() == env['FIRMWARE_SHA256'], 'ELF hash mismatch'
assert Path('/sys/class/remoteproc/remoteproc0/firmware').read_text().strip() == env['REMOTEPROC_FIRMWARE']
address = mailbox_address(elf)
fd = os.open('/dev/mem', os.O_RDONLY | os.O_SYNC)
base = address & ~(mmap.PAGESIZE - 1)
memory = mmap.mmap(fd, address-base+48, flags=mmap.MAP_SHARED, prot=mmap.PROT_READ, offset=base)
os.close(fd)
if a.inject:
    command_address = mailbox_address(elf, b'luna_m4_test_command', 4)
    fd = os.open('/dev/mem', os.O_RDWR | os.O_SYNC)
    command_base = command_address & ~(mmap.PAGESIZE - 1)
    command = mmap.mmap(fd, command_address-command_base+4, flags=mmap.MAP_SHARED,
                        prot=mmap.PROT_READ | mmap.PROT_WRITE, offset=command_base)
    print(json.dumps({'inject': a.inject, 'time': time.time(), 'monotonic': time.monotonic()}), flush=True)
    struct.pack_into('<I', command, command_address-command_base,
                     0x4c465431 if a.inject == 'fatal' else 0x4c465432)
    command.close()
    os.close(fd)
for i in range(a.seconds+1):
    words = struct.unpack_from('<12I', memory, address-base)
    print(json.dumps({'time': time.time(), 'monotonic': time.monotonic(),
                      'magic': hex(words[0]), 'main': words[2], 'worker': words[3],
                      'fatal': hex(words[4]), 'reason': words[5], 'code': hex(words[6])}), flush=True)
    if i != a.seconds:
        time.sleep(1)
