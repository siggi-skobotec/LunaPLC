# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.20)
project(luna_rtc_tests LANGUAGES C CXX)
enable_testing()
set(CMAKE_CXX_STANDARD 17)
add_executable(rtc_test rtc_test.cpp ../../../src/luna_os/rtc/cDateTime.cpp ../../../src/luna_os/rtc/cLunaRtc.cpp)
target_include_directories(rtc_test PRIVATE ../../../src)
target_compile_options(rtc_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME rtc COMMAND rtc_test)

# Test the actual embedded forward converter, not a copied calendar algorithm.
set(ZEPHYR_TIMEUTIL "${CMAKE_CURRENT_SOURCE_DIR}/../../../../zephyr/lib/utils/timeutil.c")
if(EXISTS "${ZEPHYR_TIMEUTIL}")
    target_sources(rtc_test PRIVATE "${ZEPHYR_TIMEUTIL}")
    target_include_directories(rtc_test PRIVATE include)
    target_compile_definitions(rtc_test PRIVATE __ZEPHYR__=1)
endif()
add_library(calendar_probe SHARED calendar_probe.cpp ../../../src/luna_os/rtc/cDateTime.cpp)
target_include_directories(calendar_probe PRIVATE ../../../src)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME zones COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_zones.py $<TARGET_FILE:calendar_probe>)
endif()

add_executable(bq32000_test bq32000_test.cpp
    ../../../src/luna_os/driver/device/bq32000/cBq32000.cpp
    ../../../src/luna_os/rtc/cDateTime.cpp)
target_include_directories(bq32000_test PRIVATE include ../../../src)
target_compile_options(bq32000_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME bq32000 COMMAND bq32000_test)
