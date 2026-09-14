cmake_minimum_required(VERSION 3.20.0)

get_filename_component(
    LUNA_PROJECT_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/../../../.."
    ABSOLUTE
)

set(EXTRA_CONF_FILE "${CMAKE_CURRENT_LIST_DIR}/openamp.conf")
include("${LUNA_PROJECT_ROOT}/config/conf_zephyr.cmake")

project(l260009_kwk LANGUAGES C CXX)
option(LUNA_M4_FAULT_INJECTION "Qualification-only root RAM fault trigger" OFF)
if(LUNA_M4_FAULT_INJECTION)
    target_compile_definitions(app PRIVATE LUNA_M4_FAULT_INJECTION=1)
endif()

# Source/config-derived identity, distinct from MCU serial number.
file(GLOB_RECURSE M4_ID_INPUTS CONFIGURE_DEPENDS
    "${LUNA_PROJECT_ROOT}/*.cpp" "${LUNA_PROJECT_ROOT}/*.hpp"
    "${LUNA_PROJECT_ROOT}/*.h" "${LUNA_PROJECT_ROOT}/*.tpp"
    "${LUNA_PROJECT_ROOT}/*.conf" "${LUNA_PROJECT_ROOT}/*.dts"
    "${LUNA_PROJECT_ROOT}/*.dtsi" "${LUNA_PROJECT_ROOT}/*.cmake"
    "${LUNA_PROJECT_ROOT}/*CMakeLists.txt")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${M4_ID_INPUTS})
set(M4_ID_MATERIAL "${CMAKE_CXX_COMPILER}|${BOARD}|${ZEPHYR_VERSION}|fault-test=${LUNA_M4_FAULT_INJECTION}")
foreach(input IN LISTS M4_ID_INPUTS)
    file(SHA256 "${input}" digest)
    string(APPEND M4_ID_MATERIAL "${input}:${digest}\n")
endforeach()
string(SHA256 M4_BUILD_ID "${M4_ID_MATERIAL}")
string(SUBSTRING "${M4_BUILD_ID}" 0 32 M4_BUILD_ID)
configure_file(m4_build_info.hpp.in generated/m4_build_info.hpp @ONLY)
target_include_directories(app PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")

# No additional MCUX CPU selection macro currently required.

include("${LUNA_PROJECT_ROOT}/config/conf_LunaPLC.cmake")

target_include_directories(app PRIVATE
    "${LUNA_PROJECT_ROOT}"
    "${CMAKE_CURRENT_LIST_DIR}"
)

target_sources(app PRIVATE
    app.cpp
    rpmsg_status_bridge.cpp
)
