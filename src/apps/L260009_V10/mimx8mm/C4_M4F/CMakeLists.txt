cmake_minimum_required(VERSION 3.20.0)

get_filename_component(
    LUNA_PROJECT_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/../../../.."
    ABSOLUTE
)

include("${LUNA_PROJECT_ROOT}/config/conf_zephyr.cmake")

project(l260009_kwk LANGUAGES C CXX)

# No additional MCUX CPU selection macro currently required.

include("${LUNA_PROJECT_ROOT}/config/conf_LunaPLC.cmake")

target_include_directories(app PRIVATE
    "${LUNA_PROJECT_ROOT}"
    "${CMAKE_CURRENT_LIST_DIR}"
)

target_sources(app PRIVATE
    app.cpp
)

