#set(LUNAOS_ROOT ${../CMAKE_CURRENT_LIST_DIR})
get_filename_component(
    LUNA_RTOS_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/.."
    ABSOLUTE
)

set(
    CONF_FILE
    "${LUNA_RTOS_ROOT}/config/luna_base.conf"
)

# Generate compile_commands.json for IDE and language-server integration.
#
# This must be set in the actual Zephyr application build, not in the
# outer Sysbuild project.
set(
    CMAKE_EXPORT_COMPILE_COMMANDS
    ON
    CACHE BOOL
    "Generate compile_commands.json for IDE integration"
)

find_package(
    Zephyr REQUIRED
    HINTS $ENV{ZEPHYR_BASE}
)

