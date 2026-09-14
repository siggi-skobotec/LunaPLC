# SPDX-License-Identifier: Apache-2.0
# Target-local, fail-closed adaptation of the reviewed upstream driver.
# External Zephyr sources remain untouched; only the generated build copy changes.
if(CONFIG_CAN_MCUX_FLEXCAN_FD)
    message(FATAL_ERROR "E31B recovery adaptation requires review before enabling CAN FD")
endif()
set(can_source "${ZEPHYR_BASE}/drivers/can/can_mcux_flexcan.c")
file(SHA256 "${can_source}" can_digest)
if(NOT can_digest STREQUAL "614dc59f43230265f67c83ac28f34f83b18c719ebc8a5cb9d2317251b060352c")
    message(FATAL_ERROR "Review E31B CAN recovery adaptation against changed Zephyr FlexCAN driver")
endif()
file(READ "${can_source}" can_code)
# Check entry before the SDK's void timing setter; check exit afterwards.
string(REPLACE "\tFLEXCAN_SetTimingConfig(base, &timing);"
    "\tif (FLEXCAN_EnterFreezeMode(base) != kStatus_Success) { return -ETIMEDOUT; }\n\tFLEXCAN_SetTimingConfig(base, &timing);\n\tif ((base->MCR & CAN_MCR_FRZACK_MASK) != 0U) { return -ETIMEDOUT; }"
    can_code "${can_code}")
string(REPLACE "\tFLEXCAN_EnterFreezeMode(base);\n\n\tif (UTIL_AND"
    "\tif (FLEXCAN_EnterFreezeMode(base) != kStatus_Success) { return -ETIMEDOUT; }\n\n\tif (UTIL_AND"
    can_code "${can_code}")
# Driver send failure must release the reserved mailbox (upstream leaked it).
string(REPLACE "\tif (status != kStatus_Success) {\n\t\treturn -EIO;\n\t}\n\n\treturn 0;\n}\n\nstatic int mcux_flexcan_add_rx_filter"
    "\tif (status != kStatus_Success) {\n\t\tatomic_clear_bit(data->tx_allocs, alloc);\n\t\tk_sem_give(&data->tx_allocs_sem);\n\t\treturn -EIO;\n\t}\n\n\treturn 0;\n}\n\nstatic int mcux_flexcan_add_rx_filter"
    can_code "${can_code}")
set(can_generated "${CMAKE_CURRENT_BINARY_DIR}/generated/can_mcux_flexcan_recovery.c")
file(WRITE "${can_generated}" "${can_code}")
get_target_property(can_sources drivers__can SOURCES)
list(FILTER can_sources EXCLUDE REGEX "(^|/)can_mcux_flexcan\\.c$")
set_property(TARGET drivers__can PROPERTY SOURCES "${can_sources}")
target_sources(drivers__can PRIVATE "${can_generated}")
target_include_directories(drivers__can PRIVATE "${ZEPHYR_BASE}/drivers/can")
# Iteration bound, not microseconds. Applies to the SDK and its inline functions.
zephyr_compile_definitions(FLEXCAN_MODULE_TIMEOUT=16000)
