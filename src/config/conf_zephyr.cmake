#set(LUNAOS_ROOT ${../CMAKE_CURRENT_LIST_DIR})
get_filename_component(LUNARTOS_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

set(CONF_FILE ${LUNARTOS_ROOT}/config/luna_base.conf)

set(SB_CONF_FILE
    ${LUNARTOS_ROOT}/config/luna_sysbuild.conf
    CACHE STRING "Luna sysbuild config"
)

set(mcuboot_EXTRA_CONF_FILE
    ${LUNARTOS_ROOT}/config/luna_mcuboot_debug.conf
    CACHE STRING "Extra MCUboot config fragment"
)

list(APPEND BOARD_ROOT ${LUNARTOS_ROOT})

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

