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

if(RM_ARM_TARGET STREQUAL "pm")
    rm_add_arm_images(pm f4 STM32F405xx rm_pm 0x20000 0x20000
        HSE_VALUE=8000000 USER_VECT_TAB_ADDRESS VECT_TAB_OFFSET=0x00020000U)
endif()
