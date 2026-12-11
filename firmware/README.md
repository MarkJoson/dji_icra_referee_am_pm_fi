# RM AM/FI/PM firmware reconstruction

Clean C11 implementation of the AM, FI and PM module behavior. The design docs
live in `../docs/`; the reference oracle build is in `../project/`.

## Host build

```bash
cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug
cmake --build build/host -j
ctest --test-dir build/host --output-on-failure
```

`rm_common` contains endian helpers, ring buffer, static mempool, event bus,
soft timers, CRC8/CRC16, vendor XTEA variant and SHA-256. `rm_modules` globs
`src/common/proto`, `src/modules/{am,fi,pm}`; tests glob
`tests/unit/test_*.c`.

## Layout

```
include/rm/        public headers (types, core, crypto, proto, hal, osal)
src/common/        shared core/crypto/proto/osal/hal
src/modules/       AM / FI / PM board/domain/app code
src/platform/      MCU startup/clock/linker
src/hal/           ST SPL/HAL/LL adapters + mock
vendor/            pinned third-party sources
tests/             unit, differential, SIL, vectors
```

## ARM cross build

A local ARM GCC/newlib can be used without root install:

```bash
# toolchain extracted under /home/robomaster/.local/arm-none-eabi/usr
ARM_TOOLCHAIN_ROOT=/home/robomaster/.local/arm-none-eabi/usr \
  bash tools/build_arm.sh
```

Outputs `build/arm/{am,fi,pm,fi_board,pm_board,am_board}.elf|.bin|.map`.
`fi_board` is the real STM32F0 adapter (clock/GPIO/SPI1/CAN1/SysTick/flash);
`pm_board` is the real STM32F405 adapter (clock/GPIO/EXTI/ADC1+DMA2/CAN1+2/
USART1+6/UART5/flash env/RNG); `am_board` is the real STM32F303 adapter
(48 MHz, CAN1 wire transport, four ADC1..4 + DMA1 4x512, TIM3/4 PWM, flash
factory/user/backup pages). The plain `am` and `pm` targets remain mock
link/size smokes.

## Current status

- Foundation: CRC/XTEA/SHA-256/core — tests pass.
- Protocol: A/B codec, relay/exchange/pool/router/RX/TX/ctx/A5 — tests pass.
- Modules: AM/FI/PM domain + app/supervisor + host runners.
- Host: 31/31 CTest pass; ASan/UBSan pass (`UBSAN_OPTIONS=halt_on_error=1`).
- Coverage gate: `tools/check_coverage.py --strict` **PASS** (657 reimplement
  rows, 72/72 commands, 21/21 telemetry, 0 wildcard symbols, 0 gap rows,
  typed command lengths); the negative-mutation selftest runs as CTest
  `coverage_selftest`.
- ARM: all six targets link with vendor CMSIS startup/newlib; initial SP
  words are 0x20007FE0 / 0x20001800 / 0x200168E8. Current .bss: AM 30,044 B,
  am_board 30,208 B (2,520 B stack region; static worst path 2,152 B leaves
  368 B), FI 4,368 B (mock) or
  4,344 B (real F0 board), PM 20,096 B (mock), pm_board 20,388 B; am_board
  text 26,068 B, fi_board 14,986 B, pm_board 55,924 B.
- Sign-off boundary: software gates and ARM link are signed; the real
  PM/FI boards still need powered-off wiring checks and current-limited,
  isolated no-load HIL before protection release.
