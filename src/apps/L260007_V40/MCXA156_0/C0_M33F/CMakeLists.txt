cmake_minimum_required(VERSION 3.20.0)

# Application-only settings must not leak into the board defaults or the
# generic LunaOS configuration. Sysbuild applies its MCUboot settings on top.
set(EXTRA_CONF_FILE "${CMAKE_CURRENT_LIST_DIR}/app.conf")

get_filename_component(
    LUNA_PROJECT_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/../../../.."
    ABSOLUTE
)

include("${LUNA_PROJECT_ROOT}/config/conf_zephyr.cmake")

project(l260007_bringup LANGUAGES C CXX)

target_compile_definitions(app PRIVATE
    CPU_MCXA156VPJ
)

include("${LUNA_PROJECT_ROOT}/config/conf_LunaPLC.cmake")

target_include_directories(app PRIVATE
    "${LUNA_PROJECT_ROOT}"
    "${CMAKE_CURRENT_LIST_DIR}"
)

target_sources(app PRIVATE
    app.cpp
)
