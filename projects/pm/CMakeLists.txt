# PM (STM32F4 / Cortex-M4F) subproject.

file(GLOB RM_PM_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c
)

add_library(rm_pm STATIC ${RM_PM_SOURCES})
add_library(rm::pm ALIAS rm_pm)

target_include_directories(rm_pm PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/include
    ${CMAKE_CURRENT_SOURCE_DIR}/hal/include
    ${CMAKE_CURRENT_SOURCE_DIR}/config
)

target_link_libraries(rm_pm PUBLIC
    rm::core
    rm::crypto
    rm::proto
)

rm_apply_warnings(rm_pm)

# Host-side mock HAL used by unit tests and host SIL targets.
add_library(rm_pm_mock STATIC
    ${CMAKE_CURRENT_SOURCE_DIR}/hal/mock/mock_pm_hal.c
)
add_library(rm::pm_mock ALIAS rm_pm_mock)
target_include_directories(rm_pm_mock PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/hal/mock
)
target_link_libraries(rm_pm_mock PUBLIC rm_pm)
rm_apply_warnings(rm_pm_mock)

if(RM_BUILD_TESTS)
    add_executable(pm_host targets/pm_host_main.c)
    target_link_libraries(pm_host PRIVATE rm::pm_mock)
    rm_apply_warnings(pm_host)
    add_test(NAME pm_host COMMAND pm_host)
endif()

# ---------------------------------------------------------------------------
# ARM firmware image: rm_pm_fw (STM32F405RG / Cortex-M4F).
#
# Built only for the arm-pm preset (RM_ARM_TARGET=pm from the
# arm-none-eabi-cortex-m4f.cmake toolchain).  Uses the mock-HAL SIL entry point
# (pm_arm_main.c); the vendor CMSIS startup/system files target the F405.
# ---------------------------------------------------------------------------
if(RM_ARM_TARGET STREQUAL "pm")
    set(PM_VENDOR ${PROJECT_SOURCE_DIR}/vendor/stm32cube/f4)
    set(PM_CMSIS_DEVICE
        ${PM_VENDOR}/Drivers/CMSIS/Device/ST/STM32F4xx)
    set(PM_STARTUP
        ${PM_CMSIS_DEVICE}/Source/Templates/gcc/startup_stm32f405xx.s)
    set(PM_SYSTEM
        ${PM_CMSIS_DEVICE}/Source/Templates/system_stm32f4xx.c)

    add_executable(rm_pm_fw
        ${CMAKE_CURRENT_SOURCE_DIR}/targets/pm_arm_main.c
        ${CMAKE_CURRENT_SOURCE_DIR}/hal/mock/mock_pm_hal.c
        ${PM_STARTUP}
        ${PM_SYSTEM}
    )

    target_link_libraries(rm_pm_fw PRIVATE
        rm::pm
        nosys
        m
    )

    target_include_directories(rm_pm_fw PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/hal/mock
        ${PM_CMSIS_DEVICE}/Include
        ${PM_VENDOR}/Drivers/CMSIS/Include
    )

    target_compile_definitions(rm_pm_fw PRIVATE STM32F405xx)

    target_link_options(rm_pm_fw PRIVATE
        -nostartfiles
        "-T${CMAKE_CURRENT_SOURCE_DIR}/linker/pm.ld"
        -Wl,--gc-sections
        -Wl,--print-memory-usage
    )

    set_target_properties(rm_pm_fw PROPERTIES
        OUTPUT_NAME rm_pm
        SUFFIX ".elf"
        # Place the image at the preset root (build/arm-pm/) rather than the
        # nested projects/pm/ subdirectory, next to its .bin and .map.
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
        LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/linker/pm.ld
    )

    rm_add_firmware_target(rm_pm_fw)
    # PM budget: Flash 128 KiB (0x20000), RAM 128 KiB (0x20000).
    rm_check_size_budget(rm_pm_fw FLASH 0x20000 RAM 0x20000)
endif()
