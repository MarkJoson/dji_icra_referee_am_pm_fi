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
    get_target_property(_out_name ${target_name} OUTPUT_NAME)
    if(NOT _out_name)
        set(_out_name ${target_name})
    endif()
    set(elf_file "$<TARGET_FILE:${target_name}>")
    set(bin_file "$<TARGET_FILE_DIR:${target_name}>/$<TARGET_FILE_BASE_NAME:${target_name}>.bin")
    set(map_file "$<TARGET_FILE_DIR:${target_name}>/$<TARGET_FILE_BASE_NAME:${target_name}>.map")

    # A per-target map file.  This option is appended after the toolchain's
    # generic -Wl,-Map and GNU ld honours the last occurrence.
    target_link_options(${target_name} PRIVATE
        "-Wl,-Map=${map_file}"
    )

    add_custom_command(TARGET ${target_name} POST_BUILD
        BYPRODUCTS "${CMAKE_BINARY_DIR}/${_out_name}.bin" "${CMAKE_BINARY_DIR}/${_out_name}.map"
        COMMAND ${CMAKE_OBJCOPY} -O binary ${elf_file} ${bin_file}
        COMMENT "Generating $<TARGET_FILE_BASE_NAME:${target_name}>.bin"
        VERBATIM
    )

    add_custom_command(TARGET ${target_name} POST_BUILD
        COMMAND ${CMAKE_SIZE} ${elf_file}
        COMMENT "Size analysis for ${target_name}"
        VERBATIM
    )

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

# Link the same ordered object groups as the pre-refactor firmware build.
# The board adapter and its module library must agree on public struct layouts.
function(rm_add_arm_images module series mcu board_library flash_budget ram_budget)
    string(TOUPPER "${series}" upper_series)
    string(TOLOWER "${mcu}" startup)
    set(family STM32${upper_series}xx)
    set(vendor ${PROJECT_SOURCE_DIR}/vendor/stm32cube/${series})
    set(device ${vendor}/Drivers/CMSIS/Device/ST/${family})
    foreach(variant IN ITEMS sil board)
        if(variant STREQUAL "board")
            set(image rm_${module}_board)
            set(library ${board_library})
            set(hal hal/${module}_hal_stm32${series}.c)
            set(main ${module}_arm_board_main.c)
            set(board_definitions ${ARGN})
        else()
            set(image rm_${module})
            set(library rm_${module})
            set(hal hal/mock/mock_${module}_hal.c)
            set(main ${module}_arm_main.c)
            set(board_definitions "")
        endif()
        set(target ${image}_fw)
        set(adapter ${image}_adapter)
        add_library(${adapter} OBJECT
            ${PROJECT_SOURCE_DIR}/projects/integration/${module}_proto.c
            ${hal}
            targets/${main}
            ${device}/Source/Templates/system_stm32${series}xx.c
            ${device}/Source/Templates/gcc/startup_${startup}.s
        )
        target_link_libraries(${adapter} PRIVATE ${library})
        get_filename_component(hal_dir "${hal}" DIRECTORY)
        target_include_directories(${adapter} PRIVATE
            ${hal_dir}
            ${PROJECT_SOURCE_DIR}/projects/integration
            ${device}/Include
            ${vendor}/Drivers/CMSIS/Include
            ${vendor}/Drivers/${family}_HAL_Driver/Inc
            ${PROJECT_SOURCE_DIR}/vendor/cmsis-core
        )
        target_compile_definitions(${adapter} PRIVATE ${mcu} ${board_definitions})

        add_executable(${target}
            $<TARGET_OBJECTS:rm_common>
            $<TARGET_OBJECTS:rm_crypto>
            $<TARGET_OBJECTS:rm_proto>
            $<TARGET_OBJECTS:${library}>
            $<TARGET_OBJECTS:${adapter}>
        )
        set(script ${CMAKE_CURRENT_SOURCE_DIR}/linker/${module}.ld)
        target_link_options(${target} PRIVATE -nostartfiles "-T${script}"
            -Wl,--gc-sections -Wl,--print-memory-usage)
        target_link_libraries(${target} PRIVATE c nosys)
        set_target_properties(${target} PROPERTIES LINKER_LANGUAGE C
            OUTPUT_NAME ${image} SUFFIX ".elf"
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR} LINK_DEPENDS ${script})
        rm_add_firmware_target(${target})
        rm_check_size_budget(${target} FLASH ${flash_budget} RAM ${ram_budget})
    endforeach()
endfunction()
