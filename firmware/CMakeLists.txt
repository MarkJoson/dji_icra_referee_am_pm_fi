cmake_minimum_required(VERSION 3.16)
project(rm_firmware C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(RM_BUILD_TESTS "Build host unit tests" ON)
option(RM_WERROR "Treat warnings as errors" ON)
option(RM_SANITIZE "Enable host ASan/UBSan" OFF)

if(RM_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

add_library(rm_common STATIC
    src/common/core/ringbuf.c
    src/common/core/mempool.c
    src/common/core/event.c
    src/common/core/stimer.c
    src/common/crypto/crc.c
    src/common/crypto/xtea.c
    src/common/crypto/sha256.c
)

target_include_directories(rm_common PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/config
)

set(RM_WARNINGS
    -Wall -Wextra -Wshadow -Wconversion -Wstrict-prototypes
    -Wmissing-prototypes -Wpointer-arith -Wcast-align
)
if(RM_WERROR)
    list(APPEND RM_WARNINGS -Werror)
endif()

target_compile_options(rm_common PRIVATE ${RM_WARNINGS})

# Modules and protocol are integrated by glob so parallel work can drop files
# into their own subtrees without touching this file.
file(GLOB_RECURSE RM_MODULE_SRC CONFIGURE_DEPENDS
    src/common/proto/*.c
    src/hal/mock/*.c
    src/integration/*.c
    src/modules/am/*.c
    src/modules/fi/*.c
    src/modules/pm/*.c
)
if(RM_MODULE_SRC)
    add_library(rm_modules STATIC ${RM_MODULE_SRC})
    target_link_libraries(rm_modules PUBLIC rm_common)
    target_include_directories(rm_modules PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src/common/proto
        ${CMAKE_CURRENT_SOURCE_DIR}/src/integration
        ${CMAKE_CURRENT_SOURCE_DIR}/src/modules/am/include
        ${CMAKE_CURRENT_SOURCE_DIR}/src/modules/fi/include
        ${CMAKE_CURRENT_SOURCE_DIR}/src/modules/pm/include
    )
    target_compile_options(rm_modules PRIVATE ${RM_WARNINGS})
endif()

if(RM_BUILD_TESTS)
    enable_testing()

    file(GLOB RM_TEST_SRC CONFIGURE_DEPENDS tests/unit/test_*.c)
    foreach(test_src ${RM_TEST_SRC})
        get_filename_component(test_name ${test_src} NAME_WE)
        add_executable(${test_name} ${test_src})
        target_link_libraries(${test_name} PRIVATE rm_common)
        if(TARGET rm_modules)
            target_link_libraries(${test_name} PRIVATE rm_modules)
        endif()
        target_include_directories(${test_name} PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src/common/proto
            ${CMAKE_CURRENT_SOURCE_DIR}/src/modules/am/include
            ${CMAKE_CURRENT_SOURCE_DIR}/src/modules/fi/include
            ${CMAKE_CURRENT_SOURCE_DIR}/src/modules/pm/include
            ${CMAKE_CURRENT_SOURCE_DIR}/src/hal/mock
        )
        target_compile_options(${test_name} PRIVATE ${RM_WARNINGS})
        add_test(NAME ${test_name} COMMAND ${test_name})
    endforeach()
    target_include_directories(test_pm_board PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src/hal/stm32f4/include
    )
    target_include_directories(test_fi_board PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src/hal/stm32f0/include
    )

    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME coverage_selftest
                 COMMAND ${Python3_EXECUTABLE}
                         ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_coverage_selftest.py)
    endif()

    if(TARGET rm_modules)
        foreach(target_name am fi pm)
            set(target_src ${CMAKE_CURRENT_SOURCE_DIR}/src/targets/${target_name}_host_main.c)
            if(EXISTS ${target_src})
                add_executable(${target_name}_host ${target_src})
                target_link_libraries(${target_name}_host PRIVATE rm_modules rm_common)
                target_include_directories(${target_name}_host PRIVATE
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/common/proto
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/modules/${target_name}/include
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/hal/mock
                )
                target_compile_options(${target_name}_host PRIVATE ${RM_WARNINGS})
                add_test(NAME ${target_name}_host COMMAND ${target_name}_host)
            endif()
        endforeach()
    endif()
endif()
