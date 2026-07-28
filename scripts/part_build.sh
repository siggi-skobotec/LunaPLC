#!/usr/bin/env bash
set -e

west build \
  -p always \
  -b L260007_V40 \
  -d build/L260007_v40/app \
  src/apps/L260007_V40/MCX_A156VPJ/M33_C0/ \
  -- \
  -DBOARD_ROOT=${PWD}/src \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
