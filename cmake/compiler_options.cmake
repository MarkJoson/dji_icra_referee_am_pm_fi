# Compiler options for RM firmware project
# C11 standard, no extensions

option(RM_WERROR "Treat warnings as errors" ON)

function(rm_apply_warnings target)
    target_compile_options(${target} PRIVATE
        -Wall
        -Wextra
        -Wshadow
        -Wconversion
        -Wstrict-prototypes
        -Wmissing-prototypes
        -Wpointer-arith
        -Wcast-align
    )

    if(RM_WERROR)
        target_compile_options(${target} PRIVATE -Werror)
    endif()
endfunction()
