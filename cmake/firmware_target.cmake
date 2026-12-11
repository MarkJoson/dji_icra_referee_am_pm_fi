# Helper functions for ARM firmware image targets.
#
# rm_add_firmware_target(<name>)          -> emits <name>.bin/.map and a size report
# rm_check_size_budget(<name> FLASH ... RAM ...) -> fails the build over budget
#
# Both are no-ops on host builds: the ELF target only exists when the owning
# subproject created it inside its `if(RM_ARM_TARGET ...)` branch.

include_guard(GLOBAL)

# Directory of this module, captured at include time.  CMAKE_CURRENT_LIST_DIR
# inside a function expands to the *caller's* directory on this CMake version,
# and CMAKE_CURRENT_FUNCTION_LIST_DIR needs 3.17+, so capture it here.
set(RM_FIRMWARE_TARGET_DIR "${CMAKE_CURRENT_LIST_DIR}")

# Generate the .bin/.map artefacts and print the size report for a firmware
# executable.  The target must already link against its linker script and
# should set OUTPUT_NAME (the image stem, e.g. rm_fi) and SUFFIX ".elf".
function(rm_add_firmware_target target_name)
    # Derive artefact names from the target's real output file so a target
    # named rm_fi_fw with OUTPUT_NAME rm_fi yields rm_fi.elf/.bin/.map.
    set(elf_file "$<TARGET_FILE:${target_name}>")
    set(bin_file "$<TARGET_FILE_DIR:${target_name}>/$<TARGET_FILE_BASE_NAME:${target_name}>.bin")
    set(map_file "$<TARGET_FILE_DIR:${target_name}>/$<TARGET_FILE_BASE_NAME:${target_name}>.map")

    # A per-target map file.  This option is appended after the toolchain's
    # generic -Wl,-Map and GNU ld honours the last occurrence.
    target_link_options(${target_name} PRIVATE
        "-Wl,-Map=${map_file}"
    )

    add_custom_command(TARGET ${target_name} POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary ${elf_file} ${bin_file}
        COMMENT "Generating $<TARGET_FILE_BASE_NAME:${target_name}>.bin"
        VERBATIM
    )

    add_custom_command(TARGET ${target_name} POST_BUILD
        COMMAND ${CMAKE_SIZE} ${elf_file}
        COMMENT "Size analysis for ${target_name}"
        VERBATIM
    )

    get_target_property(_out_name ${target_name} OUTPUT_NAME)
    if(NOT _out_name)
        set(_out_name ${target_name})
    endif()
    message(STATUS
        "Firmware target configured: ${target_name} -> ${_out_name}.elf|.bin|.map")
endfunction()

# Compare the image footprint against the Flash and RAM budgets.
#
# Flash usage is text + data (the .data initialisers live in Flash); RAM usage
# is data + bss.  RM_STRICT_SIZES turns an over-budget image into a build
# failure; when OFF the violation is reported as a warning.
function(rm_check_size_budget target_name)
    cmake_parse_arguments(ARG "" "FLASH;RAM" "" ${ARGN})
    if(NOT ARG_FLASH OR NOT ARG_RAM)
        message(FATAL_ERROR
            "rm_check_size_budget(${target_name}) requires FLASH and RAM limits")
    endif()

    if(RM_STRICT_SIZES)
        set(_strict TRUE)
    else()
        set(_strict FALSE)
    endif()

    add_custom_command(TARGET ${target_name} POST_BUILD
        COMMAND ${CMAKE_COMMAND}
                -DELF_FILE=$<TARGET_FILE:${target_name}>
                -DSIZE_TOOL=${CMAKE_SIZE}
                -DTARGET_NAME=${target_name}
                -DFLASH_LIMIT=${ARG_FLASH}
                -DRAM_LIMIT=${ARG_RAM}
                -DSTRICT=${_strict}
                -P ${RM_FIRMWARE_TARGET_DIR}/size_budget.cmake
        COMMENT "Checking size budget for ${target_name}"
        VERBATIM
    )
endfunction()
