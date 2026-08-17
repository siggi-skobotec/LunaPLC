#!/usr/bin/env bash
set -euo pipefail

# ------------------------------------------------------------
# Luna / MCX Debug Helper
# Starts NXP LinkServer and then launches MCUXpresso ARM GDB
# ------------------------------------------------------------

MCUX_BIN="/usr/local/mcuxpressoide-25.6.136/ide/tools/bin"

LINKSERVER="${LINKSERVER:-/usr/local/LinkServer/LinkServer}"
GDB="${MCUX_BIN}/arm-none-eabi-gdb"

TARGET_ELF="${1:-build/C0_M7F/zephyr/zephyr.elf}"
LOGFILE="${LOGFILE:-/tmp/luna_linkserver.log}"

MCU="${MCU:-MCXE31B}"
GDB_HOST="${GDB_HOST:-127.0.0.1}"
GDB_PORT="${GDB_PORT:-3333}"

# Optional: adjust this if needed
LINKSERVER_ARGS="gdbserver --port ${GDB_PORT}"

cleanup() {
    echo
    echo "Stopping LinkServer..."
    if [[ -n "${LINKSERVER_PID:-}" ]]; then
        kill "${LINKSERVER_PID}" 2>/dev/null || true
        wait "${LINKSERVER_PID}" 2>/dev/null || true
    fi
}


trap cleanup EXIT INT TERM

if [[ ! -x "${LINKSERVER}" ]]; then
    echo "ERROR: LinkServer not found or not executable:"
    echo "  ${LINKSERVER}"
    exit 1
fi

if [[ ! -x "${GDB}" ]]; then
    echo "ERROR: arm-none-eabi-gdb not found or not executable:"
    echo "  ${GDB}"
    exit 1
fi

if [[ ! -f "${TARGET_ELF}" ]]; then
    echo "ERROR: ELF file not found:"
    echo "  ${TARGET_ELF}"
    echo
    echo "Usage:"
    echo "  $0 path/to/zephyr.elf"
    echo
    echo "Optional:"
    echo "  MCU=MCXA156 GDB_PORT=3333 $0 path/to/zephyr.elf"
    exit 1
fi

rm -f "${LOGFILE}"

echo "Starting NXP LinkServer..."
echo "MCU: ${MCU}"
echo "GDB port: ${GDB_PORT}"
echo "Logfile: ${LOGFILE}"

#"${LINKSERVER}" gdbserver --gdb-port "${GDB_PORT}" "${MCU}" > "${LOGFILE}" 2>&1 &
#LINKSERVER_PID=$!

#echo "Waiting for LinkServer..."

#for i in {1..800}; do
#    if grep -q "GDB server listening on port ${GDB_PORT}" "${LOGFILE}" 2>/dev/null; then
#        echo "LinkServer is ready."
#        break
#    fi

#    if ! kill -0 "${LINKSERVER_PID}" 2>/dev/null; then
#        echo "ERROR: LinkServer exited unexpectedly."
#        echo
#        cat "${LOGFILE}"
#        exit 1
#    fi

#    sleep 0.1
#done

#if ! grep -q "GDB server listening on port ${GDB_PORT}" "${LOGFILE}" 2>/dev/null; then
#    echo "ERROR: LinkServer did not become ready."
#    echo
#    cat "${LOGFILE}"
#    exit 1
#fi

echo
echo "Starting GDB..."
echo

#    -ex "monitor reset halt" \

echo "Executing: ${GDB}" "${TARGET_ELF}" \
    -ex "set confirm off" \
    -ex "set pagination off" \
    -ex "set mi-async on" \
    -ex "target extended-remote ${GDB_HOST}:${GDB_PORT}" \


"${GDB}" "${TARGET_ELF}" \
    -ex "set confirm off" \
    -ex "set pagination off" \
    -ex "set mi-async on" \
    -ex "target extended-remote ${GDB_HOST}:${GDB_PORT}" \

