# Both installed GNU Arm toolchains and extracted Debian packages are supported.
find_program(RM_ARM_CC NAMES arm-none-eabi-gcc HINTS "$ENV{ARM_TOOLCHAIN_ROOT}/bin" REQUIRED)
get_filename_component(arm_bin "${RM_ARM_CC}" DIRECTORY)
find_program(CMAKE_OBJCOPY NAMES arm-none-eabi-objcopy HINTS "${arm_bin}" REQUIRED)
find_program(CMAKE_SIZE NAMES arm-none-eabi-size HINTS "${arm_bin}" REQUIRED)
set(CMAKE_C_COMPILER "${RM_ARM_CC}")
set(CMAKE_ASM_COMPILER "${RM_ARM_CC}")

get_filename_component(arm_root "${arm_bin}" DIRECTORY)
if(IS_DIRECTORY "${arm_root}/include/newlib")
    separate_arguments(cpu_options UNIX_COMMAND "${RM_CPU_FLAGS}")
    execute_process(COMMAND "${RM_ARM_CC}" ${cpu_options} -print-multi-directory
        OUTPUT_VARIABLE multilib OUTPUT_STRIP_TRAILING_WHITESPACE)
    set(RM_NEWLIB_INCLUDE "-isystem \"${arm_root}/include/newlib\"")
    set(RM_NEWLIB_LINK "-L\"${arm_root}/lib/arm-none-eabi/newlib/${multilib}\"")
endif()
