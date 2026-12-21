# Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.20.0)
list(PREPEND EXTRA_CONF_FILE "${CMAKE_CURRENT_LIST_DIR}/app.conf")
get_filename_component(LUNA_PROJECT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../.." ABSOLUTE)
set(LUNA_UPDATE_IDENTITY "${LUNA_PROJECT_ROOT}/boards/luna/L260009_V10/mcxn947/identity-C1_M33.json")
include("${LUNA_PROJECT_ROOT}/config/firmware_image.cmake")
include("${LUNA_PROJECT_ROOT}/config/conf_zephyr.cmake")
project(l260009_n947_C1_M33 LANGUAGES C CXX)
include("${LUNA_PROJECT_ROOT}/config/conf_LunaPLC.cmake")
target_include_directories(app PRIVATE "${LUNA_PROJECT_ROOT}" "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_CURRENT_LIST_DIR}/..")
target_sources(app PRIVATE app.cpp)

target_sources(app PRIVATE "${LUNA_PROJECT_ROOT}/common/firmware/image_set.c")
