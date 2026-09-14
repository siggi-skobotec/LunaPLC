#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generate a fresh TorizonCore Builder changes tree; never clone live state."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import sys
from m4_watchdog_manifest import mailbox_address


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--elf', type=Path, required=True)
    p.add_argument('--supervisor', type=Path, required=True)
    p.add_argument('--overlay', type=Path, required=True)
    a = p.parse_args()
    data = a.elf.read_bytes()
    mailbox_address(data)
    if b'luna_m4_test_command\0' in data:
        p.error('qualification firmware must not enter the installer')
    a.output.mkdir(parents=True, exist_ok=False)
    repo = Path(__file__).resolve().parents[2]
    source = repo / 'src/apps/L260009_V10/linux'

    def put(relative, data, mode=0o644):
        target = a.output / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
        target.chmod(mode)

    firmware = 'usr/lib/firmware/l260009/' + a.elf.name
    put(firmware, data)
    manifest = subprocess.check_output([sys.executable,
        str(repo / 'scripts/luna/m4_watchdog_manifest.py'), str(a.elf),
        '--installed', '/' + firmware, '--remoteproc-name', a.elf.name])
    put('usr/etc/luna/m4-watchdog.env', manifest, 0o600)
    for name in ('l260009-compose-supervised.py', 'l260009-m4-watchdog-start'):
        put('usr/libexec/l260009/' + name, (source / name).read_bytes(), 0o755)
    put('usr/libexec/l260009/compose-runtime.yml', (source / 'compose-runtime.yml').read_bytes())
    put('usr/libexec/l260009/l260009-m4-start',
        (source / 'l260009-m4-start-supervised').read_bytes(), 0o755)
    put('usr/libexec/l260009/m4-watchdog', a.supervisor.read_bytes(), 0o755)
    put('usr/etc/systemd/system/l260009-m4-watchdog.service',
        (source / 'l260009-m4-watchdog.service').read_bytes())
    put('usr/etc/systemd/system.conf.d/l260009-watchdog.conf',
        (source / 'l260009-watchdog.conf').read_bytes())
    put('usr/etc/systemd/system/docker-compose.service.d/99-luna-compose-recovery.conf',
        (source / '99-luna-compose-recovery.conf').read_bytes().replace(
            b'/usr/local/libexec/', b'/usr/libexec/'))
    put('usr/etc/systemd/system/docker-compose.service',
        (source / 'docker-compose-supervised.service').read_bytes().replace(
            b'/usr/local/libexec/', b'/usr/libexec/'))
    put('usr/etc/systemd/system/docker-compose.service.d/l260009.conf',
        (source / 'l260009-compose-ordering.conf').read_bytes())
    enabled = a.output / 'usr/etc/systemd/system/multi-user.target.wants/l260009-m4-watchdog.service'
    enabled.parent.mkdir(parents=True, exist_ok=True)
    enabled.symlink_to('../l260009-m4-watchdog.service')
    put('usr/lib/modules/6.6.142-7.7.0/dtb/overlays/verdin-imx8mm_luna-hmp-1gb_overlay.dtbo',
        a.overlay.read_bytes())
    # The base image already contains these files; copy exact current versions.
    for name in ('rpmsg_http_bridge.php', 'status_batches.php'):
        put('usr/share/l260009/' + name, (source / name).read_bytes())
    hashes = []
    for target in sorted(a.output.rglob('*')):
        if target.is_file() and not target.is_symlink():
            hashes.append(hashlib.sha256(target.read_bytes()).hexdigest() + '  ' +
                          str(target.relative_to(a.output)))
    put('usr/share/l260009/recovery-release.sha256', ('\n'.join(hashes) + '\n').encode())


if __name__ == '__main__':
    main()
