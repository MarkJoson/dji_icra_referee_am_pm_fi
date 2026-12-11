file(GLOB RM_PROTO_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c
)

add_library(rm_proto STATIC ${RM_PROTO_SOURCES})

add_library(rm::proto ALIAS rm_proto)

target_include_directories(rm_proto PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Protocol code builds on core helpers and crypto primitives.
target_link_libraries(rm_proto PUBLIC rm_common rm_crypto)

rm_apply_warnings(rm_proto)

if(RM_BUILD_TESTS AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt)
    add_subdirectory(tests)
endif()
