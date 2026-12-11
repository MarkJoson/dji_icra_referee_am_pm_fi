# Size-budget gate executed as a POST_BUILD script step.
#
# Invoked by rm_check_size_budget() with:
#   ELF_FILE, SIZE_TOOL, TARGET_NAME, FLASH_LIMIT, RAM_LIMIT, STRICT
#
# Flash = text + data (initialisers are stored in Flash); RAM = data + bss.

if(NOT EXISTS "${ELF_FILE}")
    message(FATAL_ERROR "size budget: missing ELF file '${ELF_FILE}'")
endif()

execute_process(
    COMMAND "${SIZE_TOOL}" "${ELF_FILE}"
    OUTPUT_VARIABLE size_out
    RESULT_VARIABLE size_rc
    ERROR_VARIABLE size_err
)
if(NOT size_rc EQUAL 0)
    message(FATAL_ERROR "size budget: '${SIZE_TOOL}' failed: ${size_err}")
endif()

# Berkeley format: header line followed by one data line:
#   text  data  bss  dec  hex  filename
string(REGEX MATCH "[0-9]+[ \t]+[0-9]+[ \t]+[0-9]+[ \t]+[0-9]+[ \t]+[0-9a-fA-F]+"
       size_line "${size_out}")
if(NOT size_line)
    message(FATAL_ERROR
        "size budget: could not parse size output:\n${size_out}")
endif()

separate_arguments(size_fields UNIX_COMMAND "${size_line}")
list(GET size_fields 0 text_size)
list(GET size_fields 1 data_size)
list(GET size_fields 2 bss_size)

math(EXPR flash_used "${text_size} + ${data_size}")
math(EXPR ram_used   "${data_size} + ${bss_size}")
math(EXPR flash_limit "${FLASH_LIMIT}")
math(EXPR ram_limit   "${RAM_LIMIT}")

math(EXPR flash_free "${flash_limit} - ${flash_used}")
math(EXPR ram_free   "${ram_limit} - ${ram_used}")

message(STATUS
    "${TARGET_NAME}: Flash ${flash_used} / ${flash_limit} B "
    "(${flash_free} free); RAM ${ram_used} / ${ram_limit} B (${ram_free} free)")

set(violations "")
if(flash_used GREATER flash_limit)
    math(EXPR flash_over "${flash_used} - ${flash_limit}")
    list(APPEND violations
        "Flash ${flash_used} B exceeds ${flash_limit} B by ${flash_over} B")
endif()
if(ram_used GREATER ram_limit)
    math(EXPR ram_over "${ram_used} - ${ram_limit}")
    list(APPEND violations
        "RAM ${ram_used} B exceeds ${ram_limit} B by ${ram_over} B")
endif()

if(violations)
    string(REPLACE ";" "\n  " violation_text "${violations}")
    if(STRICT)
        message(FATAL_ERROR
            "${TARGET_NAME} size budget exceeded:\n  ${violation_text}")
    else()
        message(WARNING
            "${TARGET_NAME} size budget exceeded:\n  ${violation_text}")
    endif()
endif()
