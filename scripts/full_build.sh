#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(
    cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
    pwd
)"

LUNA_SRC_ROOT="$(
    cd -- "${SCRIPT_DIR}/.."
    pwd
)"

if ! WORKSPACE_ROOT="$(west topdir 2>/dev/null)"; then
    echo "Fehler: Das Skript befindet sich nicht in einem initialisierten West-Workspace." >&2
    exit 1
fi

APP_DIR="${LUNA_SRC_ROOT}/src/apps/L260007_V40/MCX_A156VPJ/M33_C0"
BUILD_DIR="${WORKSPACE_ROOT}/build/L260007_V40/sb"

if [[ ! -f "${APP_DIR}/CMakeLists.txt" ]]; then
    echo "Fehler: Keine CMakeLists.txt gefunden:" >&2
    echo "  ${APP_DIR}/CMakeLists.txt" >&2
    exit 1
fi

west build \
    --pristine=always \
    --sysbuild \
    -b L260007_V40 \
    -d "${BUILD_DIR}" \
    "${APP_DIR}" #\
#    -- \
#    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON