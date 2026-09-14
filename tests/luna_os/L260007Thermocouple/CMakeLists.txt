# SPDX-FileCopyrightText: 2026 SkoBoTec UG
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)
project(luna_l260007_thermocouple_host_tests LANGUAGES CXX)

enable_testing()

add_executable(luna_laboratory_zero_test cLaboratoryZeroTest.cpp)
add_executable(luna_temperature_offset_test cTemperatureOffsetTest.cpp)
target_compile_features(luna_temperature_offset_test PRIVATE cxx_std_17)
target_include_directories(luna_temperature_offset_test PRIVATE ../../../src)
add_test(NAME luna_temperature_offset_test COMMAND luna_temperature_offset_test)
target_compile_features(luna_laboratory_zero_test PRIVATE cxx_std_17)
add_test(NAME luna_laboratory_zero_test COMMAND luna_laboratory_zero_test)

get_filename_component(
    LUNA_REPOSITORY_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/../../.."
    ABSOLUTE
)

add_executable(luna_l260007_thermocouple_test
    cL260007ThermocoupleReceiverTest.cpp
    ${LUNA_REPOSITORY_ROOT}/src/luna_os/driver/device/l260007_thermocouple/cL260007ThermocoupleReceiver.cpp
)

target_compile_features(luna_l260007_thermocouple_test PRIVATE cxx_std_17)
target_include_directories(luna_l260007_thermocouple_test PRIVATE
    ${LUNA_REPOSITORY_ROOT}/src
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(luna_l260007_thermocouple_test PRIVATE
        -Wall -Wextra -Wpedantic -Werror
    )
endif()

add_test(
    NAME luna_l260007_thermocouple_test
    COMMAND luna_l260007_thermocouple_test
)
