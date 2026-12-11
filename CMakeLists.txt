cmake_minimum_required(VERSION 3.16)

project(rm_firmware C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(RM_BUILD_TESTS "Build host unit tests" ON)
option(RM_WERROR "Treat warnings as errors" ON)
option(RM_SANITIZE "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

# Shared compiler policy and host sanitizer support.
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/compiler_options.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/sanitizers.cmake)

# CTest drives the host test suite; tests are discovered per component.
if(RM_BUILD_TESTS)
    include(CTest)
endif()

add_subdirectory(common/core)
add_subdirectory(common/crypto)
add_subdirectory(common/proto)
