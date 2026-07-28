#!/usr/bin/env bash
set -e
ROOT="${PWD}"

west build \
  -p always \
  --sysbuild \
  -b L260007_V40 \
  -d build/L260007_v40/sb \
  src/apps/L260007_V40/MCX_A156VPJ/M33_C0/ \
  -- \
  -DBOARD_ROOT=${ROOT}/src \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DSB_CONF_FILE=${ROOT}/src/config/luna_sysbuild.conf \
  -Dmcuboot_EXTRA_CONF_FILE=${ROOT}/src/config/luna_mcuboot_debug.conf \
  -Dmcuboot_EXTRA_DTC_OVERLAY_FILE=/home/skoda/Projekte/Luna/2026-05-11/Luna_v0.1/src/boards/luna/L260007_V40/luna_mcuboot.overlay  \
