# FI (STM32F0 / Cortex-M0) subproject.

file(GLOB RM_FI_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c
)

function(rm_add_fi_library target)
    add_library(${target} STATIC ${RM_FI_SOURCES})

    target_include_directories(${target} PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src/include
        ${CMAKE_CURRENT_SOURCE_DIR}/hal/include
        ${CMAKE_CURRENT_SOURCE_DIR}/config
    )

    target_link_libraries(${target} PUBLIC
        rm::core
        rm::crypto
        rm::proto
    )

    rm_apply_warnings(${target})
endfunction()

rm_add_fi_library(rm_fi)
add_library(rm::fi ALIAS rm_fi)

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

if(RM_ARM_TARGET STREQUAL "fi")
    rm_add_fi_library(rm_fi_board_core)
    target_compile_definitions(rm_fi PUBLIC FI_APP_CAN_SOURCES=1u)
    target_compile_definitions(rm_fi_board_core PUBLIC FI_APP_CAN_SOURCES=3u)

    rm_add_arm_images(fi f0 STM32F042x6 rm_fi_board_core 0x4000 0x1800)
endif()
