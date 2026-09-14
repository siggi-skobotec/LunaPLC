cmake_minimum_required(VERSION 3.20.0)

get_filename_component(
    LUNA_PROJECT_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/../../../.."
    ABSOLUTE
)

# Runtime heap statistics are required only by this target's diagnostic
# status window. Keep the option local instead of imposing its accounting
# overhead on every LunaPLC Zephyr image through luna_base.conf.
set(EXTRA_CONF_FILE "${CMAKE_CURRENT_LIST_DIR}/app.conf")

include("${LUNA_PROJECT_ROOT}/config/conf_zephyr.cmake")

project(l260009_kwk LANGUAGES C CXX)
include("${LUNA_PROJECT_ROOT}/luna_os/driver/zephyr/e31b_can_recovery.cmake")
include("${LUNA_PROJECT_ROOT}/luna_os/driver/zephyr/e31b_i2c_timeout.cmake")
set(LUNA_E31B_PANIC_TEST "0" CACHE STRING "Qualification only: 0 normal, 1 Luna panic, 2 kernel panic")
if(NOT LUNA_E31B_PANIC_TEST MATCHES "^[012]$")
    message(FATAL_ERROR "LUNA_E31B_PANIC_TEST must be 0, 1 or 2")
endif()

# This target intentionally exposes the most recent firmware build time in its
# local diagnostic banner. Generating a header during CMake configure keeps the
# displayed value tied to the built ELF instead of a manually maintained source
# string. It is application metadata and not a protocol or LunaOS identity.
string(TIMESTAMP L260009_BUILD_TIMESTAMP "%Y-%m-%d %H:%M:%S")
# Panic symbolization must distinguish incremental builds, including dirty
# sources. Hash the actual source/configuration inputs, not just Git HEAD.
file(GLOB_RECURSE L260009_ID_INPUTS CONFIGURE_DEPENDS
    "${LUNA_PROJECT_ROOT}/*.cpp" "${LUNA_PROJECT_ROOT}/*.hpp"
    "${LUNA_PROJECT_ROOT}/*.h" "${LUNA_PROJECT_ROOT}/*.tpp"
    "${LUNA_PROJECT_ROOT}/*.conf" "${LUNA_PROJECT_ROOT}/*.dts"
    "${LUNA_PROJECT_ROOT}/*.cmake" "${LUNA_PROJECT_ROOT}/CMakeLists.txt"
    "${CMAKE_CURRENT_LIST_DIR}/CMakeLists.txt")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${L260009_ID_INPUTS})
set(L260009_ID_MATERIAL "${CMAKE_CXX_COMPILER}|${BOARD}|${ZEPHYR_VERSION}|panic-test=${LUNA_E31B_PANIC_TEST}")
foreach(input IN LISTS L260009_ID_INPUTS)
    file(SHA256 "${input}" digest)
    string(APPEND L260009_ID_MATERIAL "${input}:${digest}\n")
endforeach()
string(SHA256 L260009_BUILD_ID "${L260009_ID_MATERIAL}")
string(SUBSTRING "${L260009_BUILD_ID}" 0 32 L260009_BUILD_ID)
configure_file(
    "${CMAKE_CURRENT_LIST_DIR}/l260009_build_info.hpp.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/l260009_build_info.hpp"
    @ONLY
)

# Select the concrete MCXE31B device variant for NXP MCUX SDK headers.
#
# This is an MCUX SDK device-selection macro and is independent of
# Zephyr's board/SoC selection. It controls device-specific register
# and peripheral feature definitions used by NXP SDK headers.
target_compile_definitions(app PRIVATE
    CPU_MCXE31BMPB
    LUNA_E31B_PIT_UART=1
    LUNA_E31B_PANIC_TEST=${LUNA_E31B_PANIC_TEST}
)

include("${LUNA_PROJECT_ROOT}/config/conf_LunaPLC.cmake")

target_include_directories(app PRIVATE
    "${LUNA_PROJECT_ROOT}"
    "${CMAKE_CURRENT_LIST_DIR}"
    "${CMAKE_CURRENT_BINARY_DIR}/generated"
)

target_sources(app PRIVATE
    app.cpp
    cL260009MonitorService.cpp
    cDewpointSettings.cpp
    dewpoint_eeprom.cpp
)
