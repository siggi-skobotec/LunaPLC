cmake_minimum_required(VERSION 3.20.0)

get_filename_component(
    LUNA_PROJECT_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/../../../.."
    ABSOLUTE
)

include("${LUNA_PROJECT_ROOT}/config/conf_zephyr.cmake")

project(l260009_kwk LANGUAGES C CXX)

# Select the concrete MCXE31B device variant for NXP MCUX SDK headers.
#
# This is an MCUX SDK device-selection macro and is independent of
# Zephyr's board/SoC selection. It controls device-specific register
# and peripheral feature definitions used by NXP SDK headers.
target_compile_definitions(app PRIVATE
    CPU_MCXE31BMPB
)

include("${LUNA_PROJECT_ROOT}/config/conf_LunaPLC.cmake")

target_include_directories(app PRIVATE
    "${LUNA_PROJECT_ROOT}"
    "${CMAKE_CURRENT_LIST_DIR}"
)

target_sources(app PRIVATE
    app.cpp
)

