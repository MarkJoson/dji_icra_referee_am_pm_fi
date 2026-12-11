# Host unit tests for the common layer and the FI/AM/PM subprojects.

# Common test support: all project libraries, their mock HALs and the
# integration harness are available to every test executable.
add_library(rm_test_support INTERFACE)

target_link_libraries(rm_test_support INTERFACE
    rm::fi
    rm::am
    rm::pm
    rm::fi_mock
    rm::am_mock
    rm::pm_mock
    rm::integration
)

target_include_directories(rm_test_support INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/unit
)

file(GLOB RM_TEST_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/unit/test_*.c
)

foreach(test_src ${RM_TEST_SOURCES})
    get_filename_component(test_name ${test_src} NAME_WE)
    add_executable(${test_name} ${test_src})
    target_link_libraries(${test_name} PRIVATE rm_test_support)
    rm_apply_warnings(${test_name})
    add_test(NAME ${test_name} COMMAND ${test_name})
endforeach()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME coverage_selftest
    COMMAND ${Python3_EXECUTABLE}
            ${PROJECT_SOURCE_DIR}/firmware/tools/check_coverage_selftest.py)
