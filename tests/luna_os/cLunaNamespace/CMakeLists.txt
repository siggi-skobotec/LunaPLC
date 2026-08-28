# LunaPLC 0.1.1 - CMakeLists.txt - Iteration 1
# Created: 2026-08-27
# Developed with AI-assisted software engineering tools.
# SPDX-FileCopyrightText: 2026 SkoBoTec UG
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

project(luna_namespace_host_tests LANGUAGES CXX)

enable_testing()

get_filename_component(
    LUNA_REPOSITORY_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/../../.."
    ABSOLUTE
)

add_executable(luna_namespace_test
    cLunaNamespaceTest.cpp
    ${LUNA_REPOSITORY_ROOT}/src/luna_os/core/cLunaNamespace/cLunaNamespace.cpp
    ${LUNA_REPOSITORY_ROOT}/src/luna_os/core/cLunaNamespace/cLunaDeviceRegistry.cpp
)

target_compile_features(luna_namespace_test PRIVATE cxx_std_17)

target_include_directories(luna_namespace_test PRIVATE
    ${LUNA_REPOSITORY_ROOT}/src
    ${LUNA_REPOSITORY_ROOT}/src/luna_os/core/cLunaNamespace
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(luna_namespace_test PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Werror
    )
endif()

add_test(
    NAME luna_namespace_test
    COMMAND luna_namespace_test
)
