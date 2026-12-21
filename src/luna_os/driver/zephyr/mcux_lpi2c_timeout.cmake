# SPDX-License-Identifier: Apache-2.0
# Target-local bounded driver copy; never patch the external Zephyr checkout.
if(CONFIG_I2C_MCUX_LPI2C_BUS_RECOVERY)
    message(FATAL_ERROR "Review the bounded MCUX I2C adapter before enabling GPIO bus recovery")
endif()
set(i2c_source "${ZEPHYR_BASE}/drivers/i2c/i2c_mcux_lpi2c.c")
file(SHA256 "${i2c_source}" i2c_digest)
if(NOT i2c_digest STREQUAL "9cf2f5da26728870d284ff79919021d03d61b28b69b12e3b35cef9417ff4b9fe")
    message(FATAL_ERROR "Review E31B I2C timeout adaptation against changed Zephyr driver")
endif()
file(READ "${i2c_source}" i2c_code)
string(REPLACE "k_sem_take(&data->lock, K_FOREVER)"
    "k_sem_take(&data->lock, K_MSEC(2))" i2c_code "${i2c_code}")
# Abort is bounded register-only SDK work. Mask only during ownership handoff
# and semaphore reset, never while waiting for the bus or EEPROM programming.
string(REPLACE "k_sem_take(&data->device_sync_sem, K_FOREVER);"
    "if (k_sem_take(&data->device_sync_sem, K_MSEC(2)) != 0) {\n\t\t\tunsigned int key = irq_lock();\n\t\t\tLPI2C_MasterDisableInterrupts(base, (uint32_t)kLPI2C_MasterIrqFlags);\n\t\t\tLPI2C_MasterTransferAbort(base, &data->handle);\n\t\t\tk_sem_reset(&data->device_sync_sem);\n\t\t\tirq_unlock(key);\n\t\t\tret = -ETIMEDOUT;\n\t\t\tbreak;\n\t\t}" i2c_code "${i2c_code}")
set(i2c_generated "${CMAKE_CURRENT_BINARY_DIR}/generated/i2c_mcux_lpi2c_bounded.c")
file(WRITE "${i2c_generated}" "${i2c_code}")
get_target_property(i2c_sources drivers__i2c SOURCES)
list(FILTER i2c_sources EXCLUDE REGEX "(^|/)i2c_mcux_lpi2c\\.c$")
set_property(TARGET drivers__i2c PROPERTY SOURCES "${i2c_sources}")
target_sources(drivers__i2c PRIVATE "${i2c_generated}")
target_include_directories(drivers__i2c PRIVATE "${ZEPHYR_BASE}/drivers/i2c")
zephyr_compile_definitions(I2C_RETRY_TIMES=16000)
