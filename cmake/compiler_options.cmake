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
    )

    # -Wcast-align only diagnoses alignment-increasing pointer casts on ISA
    # targets that care (ARM, where unaligned word access can fault).  The
    # code base deliberately works over byte arenas (mempool, protocol
    # reassembly) where the enclosing object is aligned by construction and
    # the cast goes through uint8_t*; GCC reports those as false positives on
    # ARM only.  Keep the check on the host, drop it for cross builds.
    if(NOT RM_ARM_TARGET)
        target_compile_options(${target} PRIVATE -Wcast-align)
    endif()

    if(RM_WERROR)
        target_compile_options(${target} PRIVATE -Werror)
    endif()
endfunction()
