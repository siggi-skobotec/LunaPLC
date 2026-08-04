# SPDX-License-Identifier: Apache-2.0

zephyr_library()

if(CONFIG_BOARD_NXP_MCXE31X_BOOT_HEADER)
    zephyr_library_sources(
    		mcxe31b/boot_header/boot_header.c 
			mcxe31b/board_early_init.c
	)
    zephyr_library_include_directories( mcxe31b/boot_header )
endif()
				
    zephyr_library_sources(
			mcxe31b/board_early_init.c
	)
    zephyr_library_include_directories( mcxe31b )
				