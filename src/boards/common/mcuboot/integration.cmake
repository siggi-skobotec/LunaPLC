# Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0
# Called inside a board's Zephyr library. The board supplies native CID policy.
function(luna_mcuboot_component_set)
    get_filename_component(luna_src "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../.." ABSOLUTE)
    zephyr_library_sources(
        "${luna_src}/common/firmware/image_set.c"
        "${luna_src}/common/firmware/journal.c"
        "${luna_src}/boards/common/mcuboot/transaction_storage.c"
        "${luna_src}/boards/common/mcuboot/boot_cohort.c")
    zephyr_library_include_directories("${luna_src}/common/firmware")
    if(CONFIG_WATCHDOG)
        zephyr_library_sources("${luna_src}/boards/common/mcuboot/boot_watchdog.c")
    endif()
    dt_chosen(luna_flash PROPERTY "zephyr,flash")
    dt_reg_addr(luna_flash_address PATH "${luna_flash}")
    dt_reg_size(luna_flash_size PATH "${luna_flash}")
    math(EXPR luna_flash_address "${luna_flash_address}")
    math(EXPR luna_flash_size "${luna_flash_size}")
    file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/luna-factory-flash.json"
        CONTENT "{\"address\": @luna_flash_address@, \"size\": @luna_flash_size@}\n" @ONLY)
endfunction()
