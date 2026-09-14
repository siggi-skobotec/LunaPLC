# SPDX-License-Identifier: Apache-2.0
# Include before Zephyr with LUNA_UPDATE_IDENTITY pointing at the target manifest.
# Both native MCUboot CID and the protected Luna metadata come from this file.
if(NOT EXISTS "${LUNA_UPDATE_IDENTITY}")
  message(FATAL_ERROR "Missing Luna firmware target manifest")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${LUNA_UPDATE_IDENTITY}")
file(READ "${LUNA_UPDATE_IDENTITY}" luna_identity_json)
string(JSON luna_image_cid GET "${luna_identity_json}" class_uuid)
# Kconfig is authoritative; a CMake CONFIG_* cache value is overwritten when
# Sysbuild imports the image configuration. Feed a generated config fragment.
set(luna_identity_conf "${CMAKE_CURRENT_BINARY_DIR}/luna-image-identity.conf")
file(CONFIGURE OUTPUT "${luna_identity_conf}" CONTENT
  "CONFIG_MCUBOOT_EXTRA_IMGTOOL_ARGS=\"--cid ${luna_image_cid} --custom-tlv-file 0xa0 '${LUNA_UPDATE_IDENTITY}'\"\n")
list(APPEND EXTRA_CONF_FILE "${luna_identity_conf}")
