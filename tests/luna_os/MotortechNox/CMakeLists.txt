# LunaPLC 0.1.1 - MOTORTECH 56.03.003 host tests
# SPDX-FileCopyrightText: 2026 SkoBoTec UG
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)
project(luna_motortech_nox_host_tests LANGUAGES CXX)

enable_testing()
get_filename_component(
    LUNA_REPOSITORY_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/../../.."
    ABSOLUTE
)

add_executable(luna_motortech_nox_test
    cMotortechNoxProtocolTest.cpp
    ${LUNA_REPOSITORY_ROOT}/src/luna_os/driver/device/motortech_nox/cMotortechNoxProtocol.cpp
)
target_compile_features(luna_motortech_nox_test PRIVATE cxx_std_17)
target_include_directories(luna_motortech_nox_test PRIVATE
    ${LUNA_REPOSITORY_ROOT}/src
)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(luna_motortech_nox_test PRIVATE
        -Wall -Wextra -Wpedantic -Werror
    )
endif()
add_test(NAME luna_motortech_nox_test COMMAND luna_motortech_nox_test)

add_executable(luna_can_recovery_test cCanRecoveryTest.cpp
    ${LUNA_REPOSITORY_ROOT}/src/luna_os/driver/device/motortech_nox/cMotortechNox.cpp
    ${LUNA_REPOSITORY_ROOT}/src/luna_os/driver/device/motortech_nox/cMotortechNoxProtocol.cpp)
target_compile_features(luna_can_recovery_test PRIVATE cxx_std_17)
target_compile_definitions(luna_can_recovery_test PRIVATE CONFIG_CAN_STATS=1)
target_include_directories(luna_can_recovery_test PRIVATE include ${LUNA_REPOSITORY_ROOT}/src)
target_compile_options(luna_can_recovery_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME luna_can_recovery_test COMMAND luna_can_recovery_test)
