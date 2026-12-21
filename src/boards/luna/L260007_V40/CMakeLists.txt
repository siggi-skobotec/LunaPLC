zephyr_library()

if(CONFIG_MCUBOOT)
  include("${CMAKE_CURRENT_SOURCE_DIR}/../../common/mcuboot/integration.cmake")
  luna_mcuboot_component_set()
  if(CONFIG_MCUBOOT_UUID_CID)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
      "${CMAKE_CURRENT_SOURCE_DIR}/update-identity.json")
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/update-identity.json" luna_identity_json)
    string(JSON luna_cid GET "${luna_identity_json}" class_uuid)
    string(REPLACE "-" "" luna_cid "${luna_cid}")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," luna_cid_bytes "${luna_cid}")
    string(JSON luna_hardware_id GET "${luna_identity_json}" hardware_id)
    string(JSON luna_mcu GET "${luna_identity_json}" mcu)
    string(JSON luna_core GET "${luna_identity_json}" core)
    configure_file(mcuboot_identity.h.in "${CMAKE_CURRENT_BINARY_DIR}/mcuboot_identity.h" @ONLY)
    zephyr_library_include_directories("${CMAKE_CURRENT_BINARY_DIR}")
    zephyr_library_sources(mcuboot_identity.c)
  endif()
  # MCUboot uses the Zephyr/NXP-style MCXA156 clock and voltage transition.
  # It intentionally does not inherit the generated application setup, which
  # also configures the application-only USB clock and pins.
  zephyr_library_sources(
    mcuboot_board.c
    mcuboot_status.c
  )
else()
  zephyr_library_sources(
    ../../../apps/L260007_V40/MCXA156_0/C0_M33F/board/board_early_init.c
    ../../../apps/L260007_V40/MCXA156_0/C0_M33F/board/clock_config.c
    ../../../apps/L260007_V40/MCXA156_0/C0_M33F/board/pin_mux.c
  )
endif()
