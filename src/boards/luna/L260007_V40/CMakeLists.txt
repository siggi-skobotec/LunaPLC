zephyr_library()

if(CONFIG_MCUBOOT)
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
