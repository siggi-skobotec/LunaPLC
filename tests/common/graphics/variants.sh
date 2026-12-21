#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
set -eu
cd "$(dirname "$0")/../../.."
app=src/apps/L260010_V10/MCXA346_0/C0_M33F
out=../temp/word-graphics/blocks
mkdir -p "$out"
python3 "$app/generate_display_layout.py" "$app/display_layout.json" "$out/display_layout.hpp"
"${CXX:-g++}" -std=c++17 -O2 -Wall -Wextra -Werror -pedantic \
    -Isrc -I"$app" -I"$out" src/common/graphics/graphics.cpp \
    "$app"/{word_display,animation,rainbow_wave,falling_background,commissioning,summer_rain,fire,digital_rain,battle,battle_scene,battle_patrol,block_fall,block_scene}.cpp \
    tests/common/graphics/variants.cpp -o "$out/variants"
"$out/variants" >"$out/block_variants.hpp"
cp "$out/block_variants.hpp" "$app/block_variants.hpp"
