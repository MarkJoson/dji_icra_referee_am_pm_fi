#!/usr/bin/env bash
# Cross-build the target applications with the locally extracted ARM GCC.
# Targets: am, fi, pm (mock peripherals), am_board, fi_board, pm_board (real
# boards).  am remains the mock-peripheral SIL build; am_board is the
# STM32F303CB HIL build.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TOOL="${ARM_TOOLCHAIN_ROOT:-/home/robomaster/.local/arm-none-eabi/usr}"
CC="$TOOL/bin/arm-none-eabi-gcc"
OBJCOPY="$TOOL/bin/arm-none-eabi-objcopy"
SIZE="$TOOL/bin/arm-none-eabi-size"
NEWLIB="$TOOL/lib/arm-none-eabi/newlib"

if [[ ! -x "$CC" ]]; then
    echo "ARM GCC not found at $CC (set ARM_TOOLCHAIN_ROOT)" >&2
    exit 2
fi

OUT="${ROOT}/build/arm"
mkdir -p "$OUT"

build_one() {
    local name="$1" define="$2" cpu="$3" newlib_sub="$4" linker="$5"
    local startup="$6" system="$7" inc_device="$8" extra="${9:-}"
    local srcs=(
        "$ROOT"/src/common/core/*.c
        "$ROOT"/src/common/crypto/*.c
        "$ROOT"/src/common/proto/*.c
        "$ROOT"/src/modules/"$name"/*.c
        "$ROOT"/src/integration/"$name"_proto.c
        "$ROOT"/src/hal/mock/mock_"$name"_hal.c
        "$ROOT"/src/targets/"$name"_arm_main.c
        "$system"
        "$startup"
    )
    local incs=(
        -I"$ROOT/include"
        -I"$ROOT/config"
        -I"$ROOT/src/common/proto"
        -I"$ROOT/src/integration"
        -I"$ROOT/src/modules/$name/include"
        -I"$ROOT/src/hal/mock"
        -I"$inc_device"
        -I"$inc_device/../../../Include"
        -I"$ROOT/vendor/cmsis-core"
        -I"$TOOL/include/newlib"
    )
    local libdir="$NEWLIB/$newlib_sub"
    echo "== building $name =="
    "$CC" $cpu -D"$define" $extra -std=c11 -Os -g \
        -ffunction-sections -fdata-sections -fstack-usage \
        "${incs[@]}" "${srcs[@]}" \
        -T "$linker" -nostartfiles -L"$libdir" -lc -lnosys \
        -Wl,--gc-sections -Wl,-Map="$OUT/$name.map" \
        -o "$OUT/$name.elf"
    "$OBJCOPY" -O binary "$OUT/$name.elf" "$OUT/$name.bin"
    "$SIZE" "$OUT/$name.elf"
}

# AM: STM32F303CB-class, Cortex-M4F hard-float
build_one am STM32F303xC \
    '-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard' \
    'thumb/v7e-m+fp/hard' \
    "$ROOT/linker/am.ld" \
    "$ROOT/vendor/stm32cube/f3/Drivers/CMSIS/Device/ST/STM32F3xx/Source/Templates/gcc/startup_stm32f303xc.s" \
    "$ROOT/vendor/stm32cube/f3/Drivers/CMSIS/Device/ST/STM32F3xx/Source/Templates/system_stm32f3xx.c" \
    "$ROOT/vendor/stm32cube/f3/Drivers/CMSIS/Device/ST/STM32F3xx/Include"

# FI: STM32F042C6-class, Cortex-M0
build_one fi STM32F042x6 \
    '-mcpu=cortex-m0 -mthumb -mfloat-abi=soft' \
    'thumb/v6-m/nofp' \
    "$ROOT/linker/fi.ld" \
    "$ROOT/vendor/stm32cube/f0/Drivers/CMSIS/Device/ST/STM32F0xx/Source/Templates/gcc/startup_stm32f042x6.s" \
    "$ROOT/vendor/stm32cube/f0/Drivers/CMSIS/Device/ST/STM32F0xx/Source/Templates/system_stm32f0xx.c" \
    "$ROOT/vendor/stm32cube/f0/Drivers/CMSIS/Device/ST/STM32F0xx/Include" \
    '-DFI_APP_CAN_SOURCES=1u'

# PM: STM32F405RG-class, Cortex-M4F hard-float
build_one pm STM32F405xx \
    '-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard' \
    'thumb/v7e-m+fp/hard' \
    "$ROOT/linker/pm.ld" \
    "$ROOT/vendor/stm32cube/f4/Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/gcc/startup_stm32f405xx.s" \
    "$ROOT/vendor/stm32cube/f4/Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/system_stm32f4xx.c" \
    "$ROOT/vendor/stm32cube/f4/Drivers/CMSIS/Device/ST/STM32F4xx/Include"


# AM real STM32F303CB board adapter (HSE 8 MHz -> 48 MHz, GPIO, TIM3/TIM4
# PWM, ADC1..ADC4 + DMA1 channels 1..4, CAN1 PB8/PB9 AF9, flash pages).
# No mock_am_hal.c and no am_arm_main.c: the board main injects a CAN wire
# transport with am_app_set_transport().
echo "== building am_board (real F3 HAL adapter) =="
"$CC" -DAM_EXTERNAL_TRANSPORT -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard \
    -DSTM32F303xC -DHSE_VALUE=8000000 \
    -DUSER_VECT_TAB_ADDRESS -DVECT_TAB_OFFSET=0x00005000U \
    -std=c11 -Os -g \
    -ffunction-sections -fdata-sections -fstack-usage \
    -I"$ROOT/include" -I"$ROOT/config" -I"$ROOT/src/common/proto" \
    -I"$ROOT/src/integration" -I"$ROOT/src/modules/am/include" \
    -I"$ROOT/src/hal/stm32f3/include" -I"$ROOT/src/targets" \
    -I"$ROOT/vendor/stm32cube/f3/Drivers/CMSIS/Device/ST/STM32F3xx/Include" \
    -I"$ROOT/vendor/stm32cube/f3/Drivers/CMSIS/Include" \
    -I"$ROOT/vendor/stm32cube/f3/Drivers/STM32F3xx_HAL_Driver/Inc" \
    -I"$ROOT/vendor/cmsis-core" -I"$TOOL/include/newlib" \
    "$ROOT"/src/common/core/*.c "$ROOT"/src/common/crypto/*.c \
    "$ROOT"/src/common/proto/*.c "$ROOT"/src/modules/am/*.c \
    "$ROOT"/src/integration/am_proto.c \
    "$ROOT"/src/hal/stm32f3/am_hal_stm32f3.c \
    "$ROOT"/src/targets/am_arm_board_main.c \
    "$ROOT"/vendor/stm32cube/f3/Drivers/CMSIS/Device/ST/STM32F3xx/Source/Templates/system_stm32f3xx.c \
    "$ROOT"/vendor/stm32cube/f3/Drivers/CMSIS/Device/ST/STM32F3xx/Source/Templates/gcc/startup_stm32f303xc.s \
    -T "$ROOT/linker/am.ld" -nostartfiles \
    -L"$NEWLIB/thumb/v7e-m+fp/hard" -lc -lnosys -Wl,--gc-sections \
    -Wl,-Map="$OUT/am_board.map" -o "$OUT/am_board.elf"
"$OBJCOPY" -O binary "$OUT/am_board.elf" "$OUT/am_board.bin"
"$SIZE" "$OUT/am_board.elf"

# FI real STM32F0 board adapter (clock/GPIO/SPI1/CAN1/SysTick/flash)
echo "== building fi_board (real F0 HAL adapter) =="
"$CC" -mcpu=cortex-m0 -mthumb -mfloat-abi=soft -DSTM32F042x6 \
    -DFI_APP_CAN_SOURCES=3u -std=c11 -Os -g \
    -ffunction-sections -fdata-sections -fstack-usage \
    -I"$ROOT/include" -I"$ROOT/config" -I"$ROOT/src/common/proto" \
    -I"$ROOT/src/integration" -I"$ROOT/src/modules/fi/include" \
    -I"$ROOT/src/hal/stm32f0/include" -I"$ROOT/src/targets" \
    -I"$ROOT/vendor/stm32cube/f0/Drivers/CMSIS/Device/ST/STM32F0xx/Include" \
    -I"$ROOT/vendor/stm32cube/f0/Drivers/CMSIS/Include" \
    -I"$ROOT/vendor/stm32cube/f0/Drivers/STM32F0xx_HAL_Driver/Inc" \
    -I"$ROOT/vendor/cmsis-core" -I"$TOOL/include/newlib" \
    "$ROOT"/src/common/core/*.c "$ROOT"/src/common/crypto/*.c \
    "$ROOT"/src/common/proto/*.c "$ROOT"/src/modules/fi/*.c \
    "$ROOT"/src/integration/fi_proto.c \
    "$ROOT"/src/hal/stm32f0/fi_hal_stm32f0.c \
    "$ROOT"/src/targets/fi_arm_board_main.c \
    "$ROOT"/vendor/stm32cube/f0/Drivers/CMSIS/Device/ST/STM32F0xx/Source/Templates/system_stm32f0xx.c \
    "$ROOT"/vendor/stm32cube/f0/Drivers/CMSIS/Device/ST/STM32F0xx/Source/Templates/gcc/startup_stm32f042x6.s \
    -T "$ROOT/linker/fi.ld" -nostartfiles \
    -L"$NEWLIB/thumb/v6-m/nofp" -lc -lnosys -Wl,--gc-sections \
    -Wl,-Map="$OUT/fi_board.map" -o "$OUT/fi_board.elf"
"$OBJCOPY" -O binary "$OUT/fi_board.elf" "$OUT/fi_board.bin"
"$SIZE" "$OUT/fi_board.elf"

# PM real STM32F405RG board adapter (HSE 8 MHz -> 168 MHz, GPIO, ADC1 +
# DMA2_Stream0, CAN1/CAN2, USART1/5/6, EXTI short-circuit inputs and the
# EasyFlash-compatible persistent store at 0x08040000).
echo "== building pm_board (real F4 HAL adapter) =="
"$CC" -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard \
    -DSTM32F405xx -DHSE_VALUE=8000000 \
    -DUSER_VECT_TAB_ADDRESS -DVECT_TAB_OFFSET=0x00020000U \
    -std=c11 -Os -g \
    -ffunction-sections -fdata-sections -fstack-usage \
    -I"$ROOT/include" -I"$ROOT/config" -I"$ROOT/src/common/proto" \
    -I"$ROOT/src/integration" -I"$ROOT/src/modules/pm/include" \
    -I"$ROOT/src/hal/stm32f4/include" -I"$ROOT/src/targets" \
    -I"$ROOT/vendor/stm32cube/f4/Drivers/CMSIS/Device/ST/STM32F4xx/Include" \
    -I"$ROOT/vendor/stm32cube/f4/Drivers/CMSIS/Include" \
    -I"$ROOT/vendor/stm32cube/f4/Drivers/STM32F4xx_HAL_Driver/Inc" \
    -I"$ROOT/vendor/cmsis-core" -I"$TOOL/include/newlib" \
    "$ROOT"/src/common/core/*.c "$ROOT"/src/common/crypto/*.c \
    "$ROOT"/src/common/proto/*.c "$ROOT"/src/modules/pm/*.c \
    "$ROOT"/src/integration/pm_proto.c \
    "$ROOT"/src/hal/stm32f4/pm_hal_stm32f4.c \
    "$ROOT"/src/targets/pm_arm_board_main.c \
    "$ROOT"/vendor/stm32cube/f4/Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/system_stm32f4xx.c \
    "$ROOT"/vendor/stm32cube/f4/Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/gcc/startup_stm32f405xx.s \
    -T "$ROOT/linker/pm.ld" -nostartfiles \
    -L"$NEWLIB/thumb/v7e-m+fp/hard" -lc -lnosys -Wl,--gc-sections \
    -Wl,-Map="$OUT/pm_board.map" -o "$OUT/pm_board.elf"
"$OBJCOPY" -O binary "$OUT/pm_board.elf" "$OUT/pm_board.bin"
"$SIZE" "$OUT/pm_board.elf"

echo "ARM build complete: $OUT"
