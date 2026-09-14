# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.20.0)
project(luna_monitor_host_tests LANGUAGES CXX)
enable_testing()
add_executable(luna_operating_program_test cOperatingProgramTest.cpp)
target_compile_features(luna_operating_program_test PRIVATE cxx_std_17)
target_include_directories(luna_operating_program_test PRIVATE ../../../src)
target_compile_options(luna_operating_program_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME luna_operating_program_test COMMAND luna_operating_program_test)
get_filename_component(LUNA_REPOSITORY_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
add_executable(luna_monitor_test
    cLunaMonitorTest.cpp
    ${LUNA_REPOSITORY_ROOT}/src/luna_os/monitor/cLunaMonitor.cpp
    ${LUNA_REPOSITORY_ROOT}/src/apps/L260009_V10/MCXE31B_0/C0_M7F/cL260009MonitorService.cpp
)
target_compile_features(luna_monitor_test PRIVATE cxx_std_17)
target_include_directories(luna_monitor_test PRIVATE ${LUNA_REPOSITORY_ROOT}/src)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(luna_monitor_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
add_test(NAME luna_monitor_test COMMAND luna_monitor_test)
add_executable(luna_dewpoint_test cDewpointSettingsTest.cpp
    ${LUNA_REPOSITORY_ROOT}/src/apps/L260009_V10/MCXE31B_0/C0_M7F/cDewpointSettings.cpp)
target_compile_features(luna_dewpoint_test PRIVATE cxx_std_17)
target_include_directories(luna_dewpoint_test PRIVATE ${LUNA_REPOSITORY_ROOT}/src)
target_compile_options(luna_dewpoint_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME luna_dewpoint_test COMMAND luna_dewpoint_test)
add_executable(luna_thermocouple_test cThermocoupleHistoryTest.cpp)
target_compile_features(luna_thermocouple_test PRIVATE cxx_std_17)
target_include_directories(luna_thermocouple_test PRIVATE ${LUNA_REPOSITORY_ROOT}/src)
target_compile_options(luna_thermocouple_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME luna_thermocouple_test COMMAND luna_thermocouple_test)
add_executable(luna_thermocouple_monitor_test cThermocoupleMonitorTest.cpp
    ${LUNA_REPOSITORY_ROOT}/src/apps/L260007_V40/MCXA156_0/C0_M33F/cThermocoupleMonitor.cpp
    ${LUNA_REPOSITORY_ROOT}/src/luna_os/monitor/cLunaMonitor.cpp)
target_compile_features(luna_thermocouple_monitor_test PRIVATE cxx_std_17)
target_include_directories(luna_thermocouple_monitor_test PRIVATE include ${LUNA_REPOSITORY_ROOT}/src)
target_compile_options(luna_thermocouple_monitor_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME luna_thermocouple_monitor_test COMMAND luna_thermocouple_monitor_test)
