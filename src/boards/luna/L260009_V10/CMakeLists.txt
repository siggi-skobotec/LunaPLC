# Copyright (c) 2026
# SPDX-License-Identifier: Apache-2.0

zephyr_library()


#
# NXP MCX E31B
#
if(CONFIG_SOC_MCXE31B)

    zephyr_library_sources(
        mcxe31b/board_early_init.c
    )

    zephyr_library_include_directories(
        mcxe31b
    )

    #
    # Optionaler NXP Boot Header
    #
    if(CONFIG_BOARD_NXP_MCXE31X_BOOT_HEADER)

        zephyr_library_sources(
            mcxe31b/boot_header/boot_header.c
        )

        zephyr_library_include_directories(
            mcxe31b/boot_header
        )

    endif()


#
# NXP i.MX8M Mini Cortex-M4F
#
elseif(CONFIG_SOC_MIMX8MM6_M4)

    #
    # Derzeit keine board-spezifischen C-Dateien nötig.
    #
    # Clock, Interrupt-Controller, IOMUX usw. kommen aus
    # Zephyr/NXP SoC-Support und dem Device Tree.
    #
    # Falls später nötig:
    #
    # zephyr_library_sources(
    #     mimx8mm6_m4/board_early_init.c
    # )
    #
    # zephyr_library_include_directories(
    #     mimx8mm6_m4
    # )


#
# NXP MCX N947
#
#elseif(CONFIG_SOC_MCXN947)

    # später


#
# NXP i.MX8M Plus Cortex-M7
#
#elseif(CONFIG_SOC_...)

    # später

endif()