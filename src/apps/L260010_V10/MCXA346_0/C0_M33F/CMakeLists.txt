# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)
list(PREPEND EXTRA_CONF_FILE "${CMAKE_CURRENT_LIST_DIR}/app.conf")
set(LUNA_NEOPIXEL_PROFILE "ws2812b-v6" CACHE STRING "NeoPixel timing profile")
set_property(CACHE LUNA_NEOPIXEL_PROFILE PROPERTY STRINGS ws2812b-v6 ws2812b-legacy)
if(LUNA_NEOPIXEL_PROFILE STREQUAL "ws2812b-legacy")
    list(PREPEND EXTRA_DTC_OVERLAY_FILE "${CMAKE_CURRENT_LIST_DIR}/ws2812b-legacy.overlay")
elseif(NOT LUNA_NEOPIXEL_PROFILE STREQUAL "ws2812b-v6")
    message(FATAL_ERROR "Unknown LUNA_NEOPIXEL_PROFILE: ${LUNA_NEOPIXEL_PROFILE}")
endif()
get_filename_component(LUNA_PROJECT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../.." ABSOLUTE)
include("${LUNA_PROJECT_ROOT}/config/conf_zephyr.cmake")
project(l260010_word_clock LANGUAGES C CXX)
include("${LUNA_PROJECT_ROOT}/config/conf_LunaPLC.cmake")
include("${LUNA_PROJECT_ROOT}/luna_os/driver/zephyr/mcux_lpi2c_timeout.cmake")

target_include_directories(app PRIVATE "${LUNA_PROJECT_ROOT}" "${CMAKE_CURRENT_LIST_DIR}")
target_sources(app PRIVATE app.cpp word_display.cpp
    "${LUNA_PROJECT_ROOT}/luna_os/driver/device/bq32000/cBq32000.cpp")

set(layout_header "${CMAKE_CURRENT_BINARY_DIR}/display_layout.hpp")
add_custom_command(OUTPUT "${layout_header}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/generate_display_layout.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/display_layout.json" "${layout_header}"
    DEPENDS generate_display_layout.py display_layout.json
    VERBATIM)
target_sources(app PRIVATE "${layout_header}")
target_include_directories(app PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

option(WORD_CLOCK_COMMISSIONING_START "Run the black and yellow commissioning sequence before clock mode" OFF)
option(WORD_CLOCK_METRICS "Measure graphics and DMA timing" ON)
target_compile_definitions(app PRIVATE
    WORD_CLOCK_COMMISSIONING_START=$<BOOL:${WORD_CLOCK_COMMISSIONING_START}>
    WORD_CLOCK_METRICS=$<BOOL:${WORD_CLOCK_METRICS}>)
target_sources(app PRIVATE animation.cpp rainbow_wave.cpp falling_background.cpp commissioning.cpp summer_rain.cpp fire.cpp digital_rain.cpp battle.cpp battle_scene.cpp battle_patrol.cpp block_fall.cpp block_scene.cpp
    "${LUNA_PROJECT_ROOT}/common/graphics/graphics.cpp")
