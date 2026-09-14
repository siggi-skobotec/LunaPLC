#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Remove inherited bundle list from a newly deployed OS-only TEZI manifest.

Builder deploy recalculates OS size but preserves an input bundle's filelist.
Combine must add the bundle and its size exactly once. Never use on final output.
"""
import json
from pathlib import Path
import sys

path = Path(sys.argv[1])
if not path.parent.name.endswith('_OS') or path.name != 'image.json':
    raise SystemExit('expected generated *_OS/image.json')
data = json.loads(path.read_text())
matched = 0
for device in data['blockdevs']:
    for part in device.get('partitions', []):
        content = part['content']
        if content.get('label') == 'otaroot':
            content.pop('filelist', None)
            matched += 1
assert matched == 1
path.write_text(json.dumps(data, indent=4) + '\n')
