set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

# Bare-metal target: there is no hosted crt0, so CMake must test the compiler
# by building a static library rather than linking an executable.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_ASM_COMPILER arm-none-eabi-gcc)
set(CMAKE_OBJCOPY arm-none-eabi-objcopy)
set(CMAKE_SIZE arm-none-eabi-size)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(RM_CPU_FLAGS "-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard")

set(CMAKE_C_FLAGS_INIT "${RM_CPU_FLAGS} -Os -ffunction-sections -fdata-sections -fstack-usage")
set(CMAKE_ASM_FLAGS_INIT "${RM_CPU_FLAGS} -x assembler-with-cpp")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${RM_CPU_FLAGS} -Wl,--gc-sections")

# This toolchain serves both AM (STM32F303CB) and PM (STM32F405RG).  RM_ARM_TARGET
# is intentionally left empty here so the arm-am / arm-pm presets each select
# their own image; ARM images never build the host SIL test harness.
set(RM_BUILD_TESTS OFF CACHE BOOL "Build host unit tests")
set(RM_SANITIZE OFF CACHE BOOL "Enable AddressSanitizer and UndefinedBehaviorSanitizer")
