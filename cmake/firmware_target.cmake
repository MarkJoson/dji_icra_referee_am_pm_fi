# Helper function for ARM firmware targets
# Generates .bin, .map files and runs size report

function(rm_add_firmware_target target_name)
    set(elf_file ${target_name}.elf)
    set(bin_file ${target_name}.bin)
    set(map_file ${target_name}.map)

    # Add -Wl,-Map option for map file generation
    target_link_options(${target_name} PRIVATE
        -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/${map_file}
    )

    # Generate .bin from .elf
    add_custom_command(TARGET ${target_name} POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${target_name}> ${bin_file}
        COMMENT "Generating ${bin_file}"
    )

    # Run size analysis
    add_custom_command(TARGET ${target_name} POST_BUILD
        COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${target_name}>
        COMMENT "Size analysis for ${target_name}"
    )

    message(STATUS "Firmware target configured: ${target_name} -> ${bin_file}")
endfunction()
