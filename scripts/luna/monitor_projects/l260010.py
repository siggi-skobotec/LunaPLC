"""Word-clock matrix and commissioning controls."""
# SPDX-License-Identifier: Apache-2.0

import json
from functools import lru_cache
from pathlib import Path
import struct

APPLICATION_ID = 0x26001010
PROCESS_ID = 0x81
POLL_SECONDS = 1.0
# Wire order of the mode command (7) and the additional status (8).
MODES = ("clock", "summer-rain", "fade", "fire", "blocks", "digital-rain", "battle", "rainbow-wave")
PHASES = ("idle", "countdown", "transition", "ambient")


def decode_preview(payload):
    mode, phase, second = struct.unpack("<BBB", payload)
    if (mode >= len(MODES) or phase >= len(PHASES) or bool(mode) != bool(phase)
            or (second >= 60 and (second != 255 or mode))):
        raise ValueError("Invalid word clock preview")
    return {"animation": MODES[mode] if mode else None, "phase": PHASES[phase],
            "second": None if second == 255 else second}


TAB = {
    "id": "l260010",
    "label": "Lüttgens Geschenk",
    "page": "/projects/l260010.html",
    "open_on_connect": True,
}
_layout = (Path(__file__).resolve().parents[3]
           / "src/apps/L260010_V10/MCXA346_0/C0_M33F/display_layout.json")


@lru_cache(maxsize=1)
def matrix_letters():
    return tuple(json.loads(_layout.read_text(encoding="utf-8"))["matrix"])


def poll_request(index):
    return (PROCESS_ID, 2, b""), index


def decode_snapshot(payload):
    cells = struct.unpack("<225H", payload)
    return ["#{:02x}{:02x}{:02x}".format(
        (cell >> 11) * 255 // 31,
        ((cell >> 5) & 63) * 255 // 63,
        (cell & 31) * 255 // 31) for cell in cells]
