add_library(rm_crypto STATIC
    src/crc.c
    src/sha256.c
    src/xtea.c
)

add_library(rm::crypto ALIAS rm_crypto)

target_include_directories(rm_crypto PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# xtea.c uses rm/core/endian.h from the core library.
target_link_libraries(rm_crypto PUBLIC rm_common)

rm_apply_warnings(rm_crypto)

if(RM_BUILD_TESTS AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt)
    add_subdirectory(tests)
endif()
