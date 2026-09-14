#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Package an already verified TEZI directory, with checksum and release notes."""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('image', type=Path)
p.add_argument('output', type=Path)
p.add_argument('notes', type=Path)
p.add_argument('--release', required=True)
a = p.parse_args()
assert (a.image / 'image.json').is_file()
a.output.mkdir(parents=True, exist_ok=True)
archive = a.output / (a.image.name + '.tar.zst')
if archive.exists():
    p.error('refusing to overwrite existing release archive')
subprocess.run(['tar', '--zstd', '-cf', str(archive), '-C', str(a.image.parent),
                a.image.name], check=True)
archive.chmod(0o600)
digest = hashlib.sha256()
with archive.open('rb') as f:
    for chunk in iter(lambda: f.read(1024 * 1024), b''):
        digest.update(chunk)
(a.output / ('SHA256SUMS.' + a.release)).write_text(digest.hexdigest() + '  ' + archive.name + '\n')
shutil.copyfile(a.notes, a.output / ('INSTALLATION-' + a.release + '.md'))
print(digest.hexdigest(), archive)
