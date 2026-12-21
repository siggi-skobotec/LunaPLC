# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.20)
project(luna_shared_tests LANGUAGES CXX)
enable_testing()
add_executable(shared_test test_shared.cpp
 ../../../src/luna_os/driver/mcu/shared/cSharedMemory.cpp
 ../../../src/common/cMemArena.cpp)
target_include_directories(shared_test PRIVATE ../../../src)
target_compile_features(shared_test PRIVATE cxx_std_17)
target_compile_options(shared_test PRIVATE -Wall -Wextra -Werror)
add_test(NAME shared_test COMMAND shared_test)
