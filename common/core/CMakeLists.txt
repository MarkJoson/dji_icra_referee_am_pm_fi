add_library(rm_common STATIC
    src/event.c
    src/mempool.c
    src/ringbuf.c
    src/stimer.c
)

add_library(rm::core ALIAS rm_common)

target_include_directories(rm_common PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/common/config
)

rm_apply_warnings(rm_common)

if(RM_BUILD_TESTS AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt)
    add_subdirectory(tests)
endif()
