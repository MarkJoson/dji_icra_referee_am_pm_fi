cmake_minimum_required(VERSION 3.16)

# ASM is enabled so the ARM subprojects can build the vendor CMSIS startup
# files.  The host build produces no assembly sources, so this is inert there.
project(rm_firmware C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(RM_BUILD_TESTS "Build host unit tests" ON)
option(RM_WERROR "Treat warnings as errors" ON)
option(RM_SANITIZE "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(RM_STRICT_SIZES "Fail the ARM build when an image exceeds its size budget" ON)

# ARM target selector.  Empty (the default) keeps the host-only build and all
# unit tests.  A value of fi/am/pm turns that subproject into a flashable
# firmware image; the value is normally supplied by the CMake toolchain file
# (see cmake/toolchains/arm-none-eabi-*.cmake and the arm-* presets).
set(RM_ARM_TARGET "" CACHE STRING "ARM firmware target to build (fi, am, pm or empty)")
set_property(CACHE RM_ARM_TARGET PROPERTY STRINGS "" fi am pm)

# Shared compiler policy and host sanitizer support.
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/compiler_options.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/sanitizers.cmake)

# Firmware image helper (rm_add_firmware_target / rm_check_size_budget).
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/firmware_target.cmake)

# CTest drives the host test suite; tests are discovered per component.
if(RM_BUILD_TESTS)
    include(CTest)
endif()

add_subdirectory(common/core)
add_subdirectory(common/crypto)
add_subdirectory(common/proto)

# Independent module subprojects.
add_subdirectory(projects/fi)
add_subdirectory(projects/am)
add_subdirectory(projects/pm)

# Shared test harness and host test suite.  The command-table bridges are
# pulled into a firmware image directly by the owning subproject, so the
# integration library and the unit tests are only needed on the host.
if(RM_BUILD_TESTS)
    add_subdirectory(projects/integration)
    add_subdirectory(tests)
endif()
