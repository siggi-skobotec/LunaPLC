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

    zephyr_library_sources(
        mimx8mm6_m4/remoteproc_clock_init.c
    )


#
# NXP MCX N947
#
elseif(CONFIG_SOC_MCXN947)
    zephyr_library_sources(mcxn947/board_early_init.c)
    if(CONFIG_MCUBOOT)
        set(luna_cids "")
        foreach(core C0_M33F C1_M33)
            set(identity "${CMAKE_CURRENT_SOURCE_DIR}/mcxn947/identity-${core}.json")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${identity}")
            file(READ "${identity}" json)
            string(JSON cid GET "${json}" class_uuid)
            string(REPLACE "-" "" cid "${cid}")
            string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${cid}")
            string(APPEND luna_cids "{${bytes}},")
        endforeach()
        file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/boot_identity.h"
             CONTENT "static const unsigned char luna_boot_cid[2][16] = {@luna_cids@};\n" @ONLY)
        zephyr_library_include_directories("${CMAKE_CURRENT_BINARY_DIR}")
        zephyr_library_sources(mcxn947/boot_identity.c)
        include("${CMAKE_CURRENT_SOURCE_DIR}/../../common/mcuboot/integration.cmake")
        luna_mcuboot_component_set()
    endif()
    if(CONFIG_SOC_MCXN947_CPU0)
        zephyr_library_sources(mcxn947/core0/clock_config.c)
        zephyr_library_include_directories(mcxn947/core0 "${CMAKE_CURRENT_SOURCE_DIR}/../../../luna_os/driver/mcu/rtc")
    else()
        # CPU0 grants CPU1 secure-master access; DTS uses the secure aliases.
        # Keep SDK instance tables consistent (CPU1 has no CMSE compiler flag).
        zephyr_compile_definitions(CPU1_IS_SECURE_MASTER=1)
        zephyr_library_sources(mcxn947/core1/clock_config.c)
        zephyr_library_include_directories(mcxn947/core1)
    endif()


#
# NXP i.MX8M Plus Cortex-M7
#
#elseif(CONFIG_SOC_...)

    # später

endif()
