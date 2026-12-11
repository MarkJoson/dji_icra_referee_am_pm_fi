# AM (STM32F3 / Cortex-M4F) subproject.

file(GLOB RM_AM_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c
)

add_library(rm_am STATIC ${RM_AM_SOURCES})
add_library(rm::am ALIAS rm_am)

target_include_directories(rm_am PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/include
    ${CMAKE_CURRENT_SOURCE_DIR}/hal/include
    ${CMAKE_CURRENT_SOURCE_DIR}/config
)

# am_app.c consumes the shared command-table bridge declared in the
# integration harness; the implementation is linked by its consumers.
target_include_directories(rm_am PRIVATE
    ${PROJECT_SOURCE_DIR}/projects/integration
)

target_link_libraries(rm_am PUBLIC
    rm::core
    rm::crypto
    rm::proto
)

rm_apply_warnings(rm_am)

# Host-side mock HAL used by unit tests and host SIL targets.
add_library(rm_am_mock STATIC
    ${CMAKE_CURRENT_SOURCE_DIR}/hal/mock/mock_am_hal.c
)
add_library(rm::am_mock ALIAS rm_am_mock)
target_include_directories(rm_am_mock PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/hal/mock
)
target_link_libraries(rm_am_mock PUBLIC rm_am)
rm_apply_warnings(rm_am_mock)

if(RM_BUILD_TESTS)
    add_executable(am_host targets/am_host_main.c)
    target_link_libraries(am_host PRIVATE rm::am_mock)
    rm_apply_warnings(am_host)
    add_test(NAME am_host COMMAND am_host)
endif()

# ---------------------------------------------------------------------------
# ARM firmware image: rm_am_fw (STM32F303CB / Cortex-M4F).
#
# Built only for the arm-am preset (RM_ARM_TARGET=am from the
# arm-none-eabi-cortex-m4f.cmake toolchain).  Uses the mock-HAL SIL entry point
# (am_arm_main.c); am_app.c pulls its command table from the integration
# harness (am_proto.c), which is compiled directly into the image.
# ---------------------------------------------------------------------------
if(RM_ARM_TARGET STREQUAL "am")
    set(AM_VENDOR ${PROJECT_SOURCE_DIR}/vendor/stm32cube/f3)
    set(AM_CMSIS_DEVICE
        ${AM_VENDOR}/Drivers/CMSIS/Device/ST/STM32F3xx)
    set(AM_STARTUP
        ${AM_CMSIS_DEVICE}/Source/Templates/gcc/startup_stm32f303xc.s)
    set(AM_SYSTEM
        ${AM_CMSIS_DEVICE}/Source/Templates/system_stm32f3xx.c)

    add_executable(rm_am_fw
        ${CMAKE_CURRENT_SOURCE_DIR}/targets/am_arm_main.c
        ${CMAKE_CURRENT_SOURCE_DIR}/hal/mock/mock_am_hal.c
        ${PROJECT_SOURCE_DIR}/projects/integration/am_proto.c
        ${AM_STARTUP}
        ${AM_SYSTEM}
    )

    target_link_libraries(rm_am_fw PRIVATE
        rm::am
        nosys
        m
    )

    target_include_directories(rm_am_fw PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/hal/mock
        ${PROJECT_SOURCE_DIR}/projects/integration
        ${AM_CMSIS_DEVICE}/Include
        ${AM_VENDOR}/Drivers/CMSIS/Include
    )

    target_compile_definitions(rm_am_fw PRIVATE STM32F303xC)

    target_link_options(rm_am_fw PRIVATE
        -nostartfiles
        "-T${CMAKE_CURRENT_SOURCE_DIR}/linker/am.ld"
        -Wl,--gc-sections
        -Wl,--print-memory-usage
    )

    set_target_properties(rm_am_fw PROPERTIES
        OUTPUT_NAME rm_am
        SUFFIX ".elf"
        # Place the image at the preset root (build/arm-am/) rather than the
        # nested projects/am/ subdirectory, next to its .bin and .map.
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
        LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/linker/am.ld
    )

    rm_add_firmware_target(rm_am_fw)
    # AM budget: Flash 100 KiB (0x19000), RAM 32 KiB (0x8000).
    rm_check_size_budget(rm_am_fw FLASH 0x19000 RAM 0x8000)
endif()
