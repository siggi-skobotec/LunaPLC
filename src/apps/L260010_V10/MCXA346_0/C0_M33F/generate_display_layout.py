# SPDX-License-Identifier: Apache-2.0
"""Compile the matrix's checked coordinate and time data into flash tables."""
import json
from pathlib import Path
import sys

source, output = map(Path, sys.argv[1:])
data = json.loads(source.read_text(encoding="utf-8"))
assert len(data["matrix"]) == 15 and all(len(row) == 15 for row in data["matrix"])
assert data["matrix"][7] == " " * 15
assert len(data["time_states"]) == 288
assert len(data["words"]) <= 64
ids = list(data["words"])
refs = []
offsets = [0]
for cells in data["words"].values():
    assert cells and all(1 <= row <= 15 and 1 <= col <= 15 for row, col in cells)
    assert len({tuple(cell) for cell in cells}) == len(cells)
    refs.extend((row - 1) * 15 + col - 1 for row, col in cells)
    offsets.append(len(refs))

def mask(words):
    return sum(1 << ids.index(word) for word in set(words))

assert data["time_states"][132] == ["ET", "ES", "ZWOELF"]
assert any(a["start"] == 720 and a["words"] == ["SUPPE", "ESSEN"] for a in data["actions"])
assert any(a["start"] == 960 and a["words"] == ["LOETKOLBEN", "AUS"] for a in data["actions"])
assert all(0 <= a["start"] < 1440 and 1 <= a["duration"] <= 1440 for a in data["actions"])

def array(name, kind, values, width=12):
    rows = (", ".join(values[i:i+width]) for i in range(0, len(values), width))
    return f"inline constexpr {kind} {name}[] = {{\n    " + ",\n    ".join(rows) + "\n};\n"

header = "#pragma once\n#include <cstdint>\nnamespace nsWordClock::layout {\n"
header += array("cells", "uint8_t", list(map(str, refs)))
header += array("offsets", "uint16_t", list(map(str, offsets)))
header += array("times", "uint64_t", [f"{mask(s):#x}ULL" for s in data["time_states"]], 6)
header += "struct sAction { uint16_t start, duration; uint64_t words; };\n"
header += array("actions", "sAction", [f"{{{a['start']}, {a['duration']}, {mask(a['words']):#x}ULL}}"
                                      for a in data["actions"]], 3)
# Preview may skip occupied blocks, never relocate a time or action word.
bottom = mask(name for name, cells in data["words"].items() if any(y >= 14 for y, x in cells))
def free(minute):
    words = mask(data["time_states"][(minute - 60) % 1440 // 5])
    for action in data["actions"]:
        if (minute - action["start"]) % 1440 < action["duration"]:
            words |= mask(action["words"])
    return not words & bottom

blocks = [free(m + 4) and free(m + 5) for m in range(0, 1440, 5)]
header += array("battleBlock", "uint16_t", [
    str(next(((i + n) % 288 for n in range(288) if blocks[(i + n) % 288]), i)) for i in range(288)])
header += f"inline constexpr auto setupWord = {ids.index('SETUP')};\n"
header += f"inline constexpr auto logoWord = {ids.index('LOGO')};\n}}\n"
output.write_text(header, encoding="utf-8")
