
cmake_minimum_required(VERSION 3.20.0)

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

include("${LUNA_PROJECT_ROOT}/config/conf_LunaRTOS.cmake")

target_include_directories(app PRIVATE
    "${LUNA_PROJECT_ROOT}"
    "${CMAKE_CURRENT_LIST_DIR}"
)

target_sources(app PRIVATE
    app.cpp
)

