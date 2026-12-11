# AM (STM32F3 / Cortex-M4F) subproject.

file(GLOB RM_AM_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c
)

function(rm_add_am_library target)
    add_library(${target} STATIC ${RM_AM_SOURCES})

    target_include_directories(${target} PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src/include
        ${CMAKE_CURRENT_SOURCE_DIR}/hal/include
        ${CMAKE_CURRENT_SOURCE_DIR}/config
    )

    # am_app.c consumes the shared command-table bridge declared in the
    # integration harness; the implementation is linked by its consumers.
    target_include_directories(${target} PRIVATE
        ${PROJECT_SOURCE_DIR}/projects/integration
    )

    target_link_libraries(${target} PUBLIC
        rm::core
        rm::crypto
        rm::proto
    )

    rm_apply_warnings(${target})
endfunction()

rm_add_am_library(rm_am)
add_library(rm::am ALIAS rm_am)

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

if(RM_ARM_TARGET STREQUAL "am")
    rm_add_am_library(rm_am_board_core)
    target_compile_definitions(rm_am_board_core PUBLIC AM_EXTERNAL_TRANSPORT)

    rm_add_arm_images(am f3 STM32F303xC rm_am_board_core 0x19000 0x8000
        HSE_VALUE=8000000 USER_VECT_TAB_ADDRESS VECT_TAB_OFFSET=0x00005000U)
endif()
