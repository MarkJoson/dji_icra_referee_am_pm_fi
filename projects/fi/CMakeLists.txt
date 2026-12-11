# FI (STM32F0 / Cortex-M0) subproject.

file(GLOB RM_FI_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c
)

add_library(rm_fi STATIC ${RM_FI_SOURCES})
add_library(rm::fi ALIAS rm_fi)

target_include_directories(rm_fi PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/include
    ${CMAKE_CURRENT_SOURCE_DIR}/hal/include
    ${CMAKE_CURRENT_SOURCE_DIR}/config
)

target_link_libraries(rm_fi PUBLIC
    rm::core
    rm::crypto
    rm::proto
)

rm_apply_warnings(rm_fi)

# Host-side mock HAL used by unit tests and host SIL targets.
add_library(rm_fi_mock STATIC
    ${CMAKE_CURRENT_SOURCE_DIR}/hal/mock/mock_fi_hal.c
)
add_library(rm::fi_mock ALIAS rm_fi_mock)
target_include_directories(rm_fi_mock PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/hal/mock
)
target_link_libraries(rm_fi_mock PUBLIC rm_fi)
rm_apply_warnings(rm_fi_mock)

if(RM_BUILD_TESTS)
    add_executable(fi_host targets/fi_host_main.c)
    target_link_libraries(fi_host PRIVATE rm::fi_mock)
    rm_apply_warnings(fi_host)
    add_test(NAME fi_host COMMAND fi_host)
endif()

# ---------------------------------------------------------------------------
# ARM firmware image: rm_fi_fw (STM32F042C6 / Cortex-M0).
#
# Built only for the arm-fi preset (RM_ARM_TARGET=fi, supplied by the
# arm-none-eabi-cortex-m0.cmake toolchain).  The mock-HAL SIL entry point
# (fi_arm_main.c) plus the vendor CMSIS startup/system files and the FI linker
# script produce the flashable .elf/.bin/.map.
# ---------------------------------------------------------------------------
if(RM_ARM_TARGET STREQUAL "fi")
    set(FI_VENDOR ${PROJECT_SOURCE_DIR}/vendor/stm32cube/f0)
    set(FI_CMSIS_DEVICE
        ${FI_VENDOR}/Drivers/CMSIS/Device/ST/STM32F0xx)
    set(FI_STARTUP
        ${FI_CMSIS_DEVICE}/Source/Templates/gcc/startup_stm32f042x6.s)
    set(FI_SYSTEM
        ${FI_CMSIS_DEVICE}/Source/Templates/system_stm32f0xx.c)

    add_executable(rm_fi_fw
        ${CMAKE_CURRENT_SOURCE_DIR}/targets/fi_arm_main.c
        ${CMAKE_CURRENT_SOURCE_DIR}/hal/mock/mock_fi_hal.c
        ${FI_STARTUP}
        ${FI_SYSTEM}
    )

    target_link_libraries(rm_fi_fw PRIVATE
        rm::fi
        nosys
    )

    target_include_directories(rm_fi_fw PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/hal/mock
        ${FI_CMSIS_DEVICE}/Include
        ${FI_VENDOR}/Drivers/CMSIS/Include
    )

    # stm32f0xx.h selects the device header from this define; the vendor
    # system file also relies on it.
    target_compile_definitions(rm_fi_fw PRIVATE STM32F042x6)

    target_link_options(rm_fi_fw PRIVATE
        -nostartfiles
        "-T${CMAKE_CURRENT_SOURCE_DIR}/linker/fi.ld"
        -Wl,--gc-sections
        -Wl,--print-memory-usage
    )

    set_target_properties(rm_fi_fw PROPERTIES
        OUTPUT_NAME rm_fi
        SUFFIX ".elf"
        # Place the image at the preset root (build/arm-fi/) rather than the
        # nested projects/fi/ subdirectory, next to its .bin and .map.
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
        LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/linker/fi.ld
    )

    rm_add_firmware_target(rm_fi_fw)
    # FI budget: Flash 16 KiB (0x4000), RAM 6 KiB (0x1800).
    rm_check_size_budget(rm_fi_fw FLASH 0x4000 RAM 0x1800)
endif()
