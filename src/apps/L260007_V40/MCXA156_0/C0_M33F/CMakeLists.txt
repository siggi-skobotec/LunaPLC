cmake_minimum_required(VERSION 3.20.0)

# Application-only settings must not leak into the board defaults or the
# generic LunaOS configuration. Sysbuild applies its MCUboot settings on top.
list(PREPEND EXTRA_CONF_FILE "${CMAKE_CURRENT_LIST_DIR}/app.conf")
list(REMOVE_DUPLICATES EXTRA_CONF_FILE)
if(NOT DTC_OVERLAY_FILE)
  set(DTC_OVERLAY_FILE "${CMAKE_CURRENT_LIST_DIR}/usb.overlay" CACHE STRING "L260007 service USB nodes" FORCE)
endif()

get_filename_component(
    LUNA_PROJECT_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/../../../.."
    ABSOLUTE
)

set(LUNA_UPDATE_IDENTITY "${LUNA_PROJECT_ROOT}/boards/luna/L260007_V40/update-identity.json")
include("${LUNA_PROJECT_ROOT}/config/firmware_image.cmake")
include("${LUNA_PROJECT_ROOT}/config/conf_zephyr.cmake")

project(l260007_bringup LANGUAGES C CXX)

if(CONFIG_LUNA_USB_UPDATE)
  target_sources(app PRIVATE
    "${LUNA_PROJECT_ROOT}/common/firmware/journal.c"
    "${LUNA_PROJECT_ROOT}/common/firmware/image_set.c"
    "${LUNA_PROJECT_ROOT}/boards/common/mcuboot/transaction_storage.c"
    "${LUNA_PROJECT_ROOT}/boards/common/mcuboot/update_service.cpp")
  target_include_directories(app PRIVATE "${LUNA_PROJECT_ROOT}/common/firmware")
endif()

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
    cThermocoupleMonitor.cpp
)
