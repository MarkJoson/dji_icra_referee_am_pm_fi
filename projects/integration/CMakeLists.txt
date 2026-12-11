# Shared integration harness binding the FI/AM/PM command tables to the
# common protocol stack.  Host tests and SIL board targets use this library.

file(GLOB RM_INTEGRATION_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/*.c
)

add_library(rm_integration STATIC ${RM_INTEGRATION_SOURCES})
add_library(rm::integration ALIAS rm_integration)

target_include_directories(rm_integration PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(rm_integration PUBLIC
    rm::fi
    rm::am
    rm::pm
)

# am_app.c consumes the command-table bridge implemented here, so consumers of
# rm_am must also link the integration archive.  The back-edge forms a static
# library cycle, which CMake resolves by rescanning the archives.
target_link_libraries(rm_am PRIVATE rm_integration)

rm_apply_warnings(rm_integration)
