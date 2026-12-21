# Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.20.0)
if(NOT DTC_OVERLAY_FILE)
    set(DTC_OVERLAY_FILE "${CMAKE_CURRENT_LIST_DIR}/usb.overlay")
endif()
list(PREPEND EXTRA_CONF_FILE "${CMAKE_CURRENT_LIST_DIR}/app.conf")
get_filename_component(LUNA_PROJECT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../.." ABSOLUTE)
set(LUNA_UPDATE_IDENTITY "${LUNA_PROJECT_ROOT}/boards/luna/L260009_V10/mcxn947/identity-C0_M33F.json")
include("${LUNA_PROJECT_ROOT}/config/firmware_image.cmake")
include("${LUNA_PROJECT_ROOT}/config/conf_zephyr.cmake")
project(l260009_n947_C0_M33F LANGUAGES C CXX)
include("${LUNA_PROJECT_ROOT}/config/conf_LunaPLC.cmake")
target_include_directories(app PRIVATE "${LUNA_PROJECT_ROOT}" "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_CURRENT_LIST_DIR}/..")
target_sources(app PRIVATE app.cpp)
target_sources(app PRIVATE
    "${LUNA_PROJECT_ROOT}/common/firmware/journal.c"
    "${LUNA_PROJECT_ROOT}/common/firmware/image_set.c"
    "${LUNA_PROJECT_ROOT}/boards/common/mcuboot/transaction_storage.c"
    "${LUNA_PROJECT_ROOT}/boards/common/mcuboot/update_service.cpp")
target_include_directories(app PRIVATE "${LUNA_PROJECT_ROOT}/common/firmware")
