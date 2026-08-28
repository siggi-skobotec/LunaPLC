# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

project(luna_desab_stack_host_tests LANGUAGES CXX)

enable_testing()

get_filename_component(
    LUNA_REPOSITORY_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/../../.."
    ABSOLUTE
)

add_executable(luna_desab_stack_test
    cDeSABStackTest.cpp
    ${LUNA_REPOSITORY_ROOT}/src/luna_os/core/DeSAB/cPackage.cpp
    ${LUNA_REPOSITORY_ROOT}/src/luna_os/core/DeSAB/cvDeSABReceiveService.cpp
    ${LUNA_REPOSITORY_ROOT}/src/luna_os/core/DeSAB/cDeSABManager.cpp
    ${LUNA_REPOSITORY_ROOT}/src/luna_os/core/DeSAB/cDeSABPeerRecord.cpp
    ${LUNA_REPOSITORY_ROOT}/src/luna_os/core/DeSAB/cDeSABRouter.cpp
    ${LUNA_REPOSITORY_ROOT}/src/luna_os/core/DeSAB/cDeSABStack.cpp
)

target_compile_features(luna_desab_stack_test PRIVATE cxx_std_17)

target_include_directories(luna_desab_stack_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/include
    ${LUNA_REPOSITORY_ROOT}/src
    ${LUNA_REPOSITORY_ROOT}/src/luna_os/core/DeSAB
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(luna_desab_stack_test PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Werror
    )
endif()

add_test(
    NAME luna_desab_stack_test
    COMMAND luna_desab_stack_test
)
