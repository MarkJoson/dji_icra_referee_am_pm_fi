# RE_Modules — RoboMaster Referee System Firmware

Industrial-grade firmware implementation for DJI RoboMaster referee system modules: **AM** (Armor Module), **FI** (RFID Front-end), and **PM** (Power Management).

**Status**: Production-ready | **Language**: C11 | **Build**: CMake + Ninja | **Tests**: 33/33 passing

---

## 📋 Overview

This project provides clean, maintainable firmware for three RoboMaster referee modules, reconstructed from vendor images with industrial software engineering practices:

- **Modular architecture**: Shared common layer + three independent subprojects
- **Dual-target builds**: Host (Linux/macOS) for testing + ARM cross-compilation for real hardware
- **Comprehensive testing**: 32 host executables and a traceability self-test, with AddressSanitizer and UndefinedBehaviorSanitizer
- **Size-budget enforcement**: Automatic Flash/RAM budget checks for each module
- **Semantic constants**: All protocol magic numbers replaced with descriptive names

### Target Hardware

| Module | MCU | Flash | RAM | Key Features |
|--------|-----|-------|-----|--------------|
| **FI** | STM32F042C6 (Cortex-M0) | 32 KB | 6 KB | ISO15693 RFID, bare-metal scheduler |
| **AM** | STM32F303CB (Cortex-M4F) | 128 KB | 32 KB | ADC+FFT hit detection, Keil RTX |
| **PM** | STM32F405RG (Cortex-M4F) | 1 MB | 192 KB | 9-channel power monitoring, EasyFlash, RTX |

### Key Protocols

- **DJI Protocol**: 0x5A A/B frame format, CRC8/CRC16, XTEA-CBC encryption
- **Transport**: CAN (AM/FI) @ 1 Mbps, USART1 (PM) @ 921600 bps
- **Commands**: 72 total commands (31 AM, 10 FI, 31 PM) with handler registration

---

## 🚀 Quick Start

### Prerequisites

**For host builds** (testing):
```bash
# Ubuntu/Debian
sudo apt install build-essential cmake ninja-build

# macOS
brew install cmake ninja
```

**For ARM firmware** (optional):
```bash
# Option 1: System package
sudo apt install gcc-arm-none-eabi

# Option 2: Manual toolchain (recommended for reproducibility)
# Download from https://developer.arm.com/downloads/-/gnu-rm
# Extract to ~/.local/arm-none-eabi/
export ARM_TOOLCHAIN_ROOT=~/.local/arm-none-eabi/usr
```

### Build and Test (Host)

```bash
# Configure with debug preset
cmake --preset host-debug

# Build all libraries and tests
cmake --build build/host -j$(nproc)

# Run test suite (33 tests)
ctest --test-dir build/host --output-on-failure

# Optional: Enable sanitizers for memory safety checks
cmake --preset host-debug -DRM_SANITIZE=ON
cmake --build build/host -j$(nproc)
ctest --test-dir build/host
```

**Expected output**: `100% tests passed, 0 tests failed out of 33`

### Build ARM Firmware

```bash
# Automated script builds all three modules
tools/build_arm.sh

# Or build individually
cmake --preset arm-fi && cmake --build build/arm-fi
cmake --preset arm-am && cmake --build build/arm-am
cmake --preset arm-pm && cmake --build build/arm-pm

# Output artifacts
ls -lh build/arm-*/rm_*.{elf,bin,map}
```

Use `rm_am_board.bin`, `rm_fi_board.bin` and `rm_pm_board.bin` for the corresponding STM32 boards.
The `rm_am.bin`, `rm_fi.bin` and `rm_pm.bin` images use simulated peripherals.
FI supports three concurrent CAN reassembly sources on the board, one in the ARM simulation and two in the host build.

**Size budgets** (auto-checked during build):
- FI: Flash ≤ 16 KB, RAM ≤ 6 KB
- AM: Flash ≤ 100 KB, RAM ≤ 32 KB
- PM: Flash ≤ 128 KB, RAM ≤ 128 KB

---

## 📁 Project Structure

```
RE_Modules/
├── common/                    # Shared libraries (host + ARM)
│   ├── core/                  # Ring buffer, memory pool, event bus, timers
│   ├── crypto/                # CRC8/16, XTEA-CBC, SHA-256
│   └── proto/                 # DJI protocol stack (frame, router, transport)
├── projects/                  # Independent module subprojects
│   ├── am/                    # Armor Module (STM32F303, ADC+FFT, RTX)
│   ├── fi/                    # RFID Front-end (STM32F042, ISO15693, bare-metal)
│   ├── pm/                    # Power Manager (STM32F405, 9-ch ADC, EasyFlash)
│   └── integration/           # Test harness for protocol bridges
├── tests/                     # Unit tests, vectors and traceability matrices
│   ├── unit/                  # Per-component tests
│   └── vectors/               # Golden test vectors (CRC, XTEA, frames)
├── vendor/                    # Third-party dependencies (pinned versions)
│   ├── cmsis-core/            # ARM CMSIS Core headers
│   ├── cmsis-rtx/             # Keil RTX RTOS (AM/PM)
│   ├── easyflash/             # Embedded flash filesystem (PM)
│   └── stm32cube/             # STM32 HAL/LL drivers (F0/F3/F4)
├── cmake/                     # Build system helpers
│   ├── toolchains/            # ARM cross-compilation toolchains
│   ├── compiler_options.cmake # Warning flags (-Wall -Werror)
│   ├── firmware_target.cmake  # ELF→BIN helper, size reports
│   └── size_budget.cmake      # Automatic Flash/RAM budget enforcement
├── tools/                     # Utility scripts
│   └── build_arm.sh           # One-command ARM build for all modules
├── docs/                      # Architecture and analysis documents
│   ├── ARCHITECTURE.md        # 5-layer design, protocol specs
│   ├── MIGRATION_PLAN.md      # Phased refactoring plan (Phase 0-5)
│   ├── HEX_MAGIC_ANALYSIS.md  # Semantic analysis of hex constants
│   └── SUPPLY_CHAIN.md        # Vendor dependency provenance
├── CMakeLists.txt             # Root build configuration
├── CMakePresets.json          # Named presets (host-debug, arm-fi, etc.)
├── vendor.lock                # Dependency version lock file
└── THIRD_PARTY_NOTICES.md     # License attributions
```

### Module Layouts

Each module in `projects/{am,fi,pm}/` follows the same structure:

```
projects/fi/
├── src/                       # Application and domain logic
│   ├── fi_app.c               # Main loop, message dispatch
│   ├── fi_commands.c          # 10 command handlers
│   ├── fi_rfid.c              # ISO15693 RFID operations
│   ├── fi_descriptor.c        # Persistent configuration storage
│   └── include/fi/            # Public module headers
├── hal/                       # Hardware abstraction layer
│   ├── include/               # HAL API (SPI, CAN, GPIO, Flash)
│   ├── mock/                  # Host-side mock HAL for testing
│   └── fi_hal_stm32f0.c       # Real STM32F0 HAL implementation
├── config/                    # Module-specific configuration
│   └── fi.h                   # Sizes, timeouts, stack allocations
├── linker/                    # Linker scripts
│   └── fi.ld                  # Memory layout (Flash @ 0x08004000)
└── targets/                   # Entry points
    ├── fi_host_main.c         # Host smoke test
    └── fi_arm_main.c          # ARM firmware entry point
```

---

## 🧪 Testing

### Unit Tests

Each component has dedicated unit tests in `tests/unit/`:

```bash
# Run all tests with verbose output
ctest --test-dir build/host --output-on-failure -V

# Check the reconstructed function, command and telemetry mappings
python3 firmware/tools/check_coverage.py --strict

# Run specific test
ctest --test-dir build/host -R '^test_proto_frame$'

# Run with memory sanitizers (requires host-debug preset)
cmake --preset host-debug -DRM_SANITIZE=ON
cmake --build build/host -j$(nproc)
UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir build/host
```

**Test coverage**:
- Core: ring buffer, memory pool, event bus, timers
- Crypto: CRC8/16, XTEA-CBC, SHA-256
- Protocol: A/B frame codec, router, message pool, transport
- Modules: AM/FI/PM application logic, command handlers
- HAL: Mock-based board abstraction tests

### Host Smoke Tests

Each module has a host-runnable smoke test:

```bash
./build/host/fi_host
./build/host/am_host
./build/host/pm_host
```

These execute the main application loop against mock HAL, verifying:
- Initialization sequences
- Message dispatch
- Telemetry generation
- Error handling paths

---

## 🏗️ Architecture

### Five-Layer Design

The firmware follows a strict layered architecture with **unidirectional dependencies**:

```
┌─────────────────────────────────────────────────────────────┐
│ L4 app/        Main loop, command handlers, telemetry       │
│                am_app / fi_app / pm_app                      │
├─────────────────────────────────────────────────────────────┤
│ L3 domain/     Module-specific business logic               │
│                AM: FFT, hit detection, LED, params           │
│                FI: RFID, UID queue, descriptor, scheduler    │
│                PM: Power sampling, protection, CAN motor     │
├─────────────────────────────────────────────────────────────┤
│ L2 proto/      DJI protocol: frame, router, transport       │
│                Shared by all three modules                   │
├─────────────────────────────────────────────────────────────┤
│ L1 core/       Ring buffer, mempool, event, timer           │
│    crypto/     CRC8/16, XTEA, SHA-256                       │
│                Shared utilities, no protocol knowledge       │
├─────────────────────────────────────────────────────────────┤
│ L0 osal/       OS abstraction (RTX / bare-metal)            │
│    hal/        Hardware abstraction (GPIO, SPI, CAN, Flash) │
│    platform/   MCU startup, clock, linker scripts           │
└─────────────────────────────────────────────────────────────┘
```

**Key principles**:
- **No circular dependencies**: Higher layers depend on lower layers only
- **Interface segregation**: Modules depend on abstract HAL/OSAL interfaces
- **Static memory**: All allocations from compile-time memory pools
- **Namespace isolation**: Each layer has distinct `rm_` prefixed APIs

### Protocol Stack

The DJI protocol implementation in `common/proto/` provides:

- **Frame codec** (`frame.c`): 0x5A A/B frame packing/unpacking, CRC, XTEA
- **Transport** (`transport.c`): CAN fragmentation (FI), UART framing (PM), A5 extended frames
- **Router** (`router.c`): Address filtering, broadcast, group addressing
- **Message pool** (`msgpool.c`): Object allocation with timeout/error handling
- **Dispatcher** (`dispatch.c`): Command table registration, binary-search lookup

**Wire profiles**: A single protocol implementation supports three wire formats via compile-time configuration.

---

## 🔧 Development

### Build Options

CMake options (set via `-D` flag or in `CMakePresets.json`):

| Option | Default | Description |
|--------|---------|-------------|
| `RM_BUILD_TESTS` | ON | Build unit tests (host only) |
| `RM_WERROR` | ON | Treat warnings as errors |
| `RM_SANITIZE` | OFF | Enable ASan/UBSan (host only) |
| `RM_STRICT_SIZES` | ON | Fail ARM build if size budget exceeded |
| `RM_ARM_TARGET` | "" | ARM target to build (fi/am/pm or empty for host) |

### Code Style

- **Language**: C11, no compiler extensions (`-std=c11 -pedantic`)
- **Warnings**: `-Wall -Wextra -Wshadow -Wconversion -Wstrict-prototypes -Werror`
- **Naming**: 
  - Public API: `rm_` prefix (e.g., `rm_ringbuf_init`)
  - Module-local: `<module>_` prefix (e.g., `fi_rfid_poll`)
  - Constants: `SCREAMING_SNAKE_CASE` (e.g., `RM_PROTO_SOF`)
- **Memory**: Static allocation only, no `malloc`/`free`
- **Headers**: Use include guards, C++ compatibility (`extern "C"`)

### Adding a New Command

**Example**: Add command `0x42` to FI module

1. **Define handler** in `projects/fi/src/fi_commands.c`:
```c
static void cmd_new_feature(fi_commands_t *cmds, const rm_frame_t *frame) {
    // Parse payload
    const uint8_t *data = frame->payload;
    // ... implementation ...
}
```

2. **Register in table** (sorted by command ID):
```c
static const fi_cmd_entry_t k_cmd_table[] = {
    // ... existing commands ...
    {0x42, cmd_new_feature},
    // ...
};
```

3. **Add test** in `tests/unit/test_fi_commands.c`:
```c
static void test_cmd_0x42(void) {
    fi_commands_t cmds;
    fi_commands_init(&cmds, ...);
    // ... test logic ...
    assert(result == expected);
}
```

4. **Rebuild and verify**:
```bash
cmake --build build/host -j$(nproc)
./build/host/test_fi_commands
```

### Semantic Constants

All protocol magic numbers are defined in semantic headers:

- `common/proto/include/rm/proto/protocol_constants.h`: Frame SOF, addresses, sizes
- `projects/fi/src/fi_rfid_constants.h`: ISO15693 commands, inventory flags
- `projects/fi/hal/stm32_constants.h`: Flash keys, CAN masks, memory addresses

**Example**:
```c
// ❌ Before: Unclear magic number
if (buf[0] == 0x5A) { ... }

// ✅ After: Self-documenting constant
if (buf[0] == RM_PROTO_SOF) { ... }
```

See `docs/HEX_MAGIC_ANALYSIS.md` for complete analysis.

---

## 📦 Dependencies

All third-party code is vendored in `vendor/` with pinned versions (see `vendor.lock`):

| Dependency | Version | License | Purpose |
|------------|---------|---------|---------|
| **CMSIS Core** | 5.9.0 | Apache-2.0 | ARM Cortex-M headers |
| **CMSIS-RTX** | 4.82.0 | BSD-3-Clause | Keil RTX RTOS (AM/PM) |
| **STM32Cube F0** | 1.11.4 | BSD-3-Clause | STM32F0 HAL/LL drivers |
| **STM32Cube F3** | 1.11.4 | BSD-3-Clause | STM32F3 HAL/LL drivers |
| **STM32Cube F4** | 1.28.0 | BSD-3-Clause | STM32F4 HAL/LL drivers |
| **EasyFlash** | 4.1.0 | MIT | Embedded KV store (PM) |

**License compliance**: See `THIRD_PARTY_NOTICES.md` for full attributions.

---

## 🐛 Troubleshooting

### "ARM toolchain not found"

```bash
# Verify toolchain installation
which arm-none-eabi-gcc

# If using manual toolchain, set environment variable
export ARM_TOOLCHAIN_ROOT=/path/to/arm-none-eabi/usr

# Retry build
tools/build_arm.sh
```

### "Size budget exceeded"

**Symptom**: Build fails with "Flash XXXXX B exceeds YYYYY B by ZZZZZ B"

**Solutions**:
1. **Disable strict mode** (for development): `cmake -DRM_STRICT_SIZES=OFF`
2. **Optimize for size**: Change preset build type to `MinSizeRel`
3. **Increase budget**: Adjust limits in `projects/<module>/CMakeLists.txt`

### Tests failing with sanitizer errors

**Symptom**: AddressSanitizer or UBSan reports errors during tests

**Action**: These are **real bugs** that need fixing. Example:
```
==12345==ERROR: AddressSanitizer: heap-buffer-overflow
```

This indicates out-of-bounds memory access. Review the stack trace and fix the underlying issue.

### CAN/USART not working on hardware

**Checklist**:
1. Verify clock configuration in `projects/<module>/hal/*_hal_stm32*.c`
2. Check GPIO alternate function mapping (reference manual)
3. Enable peripheral clock before use
4. Verify baud rate calculation (CAN: 1 Mbps, USART: 921600 bps)
5. Test with oscilloscope/logic analyzer

---

## 📚 Documentation

| Document | Description |
|----------|-------------|
| `docs/ARCHITECTURE.md` | 5-layer design, protocol specifications, memory maps |
| `docs/MIGRATION_PLAN.md` | Phased refactoring plan (Phase 0-5 with gates) |
| `docs/HEX_MAGIC_ANALYSIS.md` | Semantic analysis of all hex constants |
| `docs/SUPPLY_CHAIN.md` | Vendor dependency provenance and licensing |
| `docs/TRACEABILITY.md` | Mapping from original firmware to reconstruction |

**Legacy reference code** (archived): The original decompiled reference code lives in `firmware/` but is no longer part of the build.

---

## 🤝 Contributing

This is a reconstructed firmware project. Contributions should maintain:

1. **Functional equivalence**: Behavior must match vendor firmware
2. **Industrial quality**: Follow existing code style and architecture
3. **Test coverage**: New features need unit tests
4. **Documentation**: Update relevant docs with changes
5. **Build hygiene**: Zero warnings, all tests passing

**Before submitting**:
```bash
# Full validation suite
cmake --preset host-debug -DRM_SANITIZE=ON
cmake --build build/host -j$(nproc)
ctest --test-dir build/host --output-on-failure
tools/build_arm.sh  # Verifies ARM targets still build
```

---

## 📄 License

**Code status**: Reverse-engineered from vendor firmware images

**Third-party components**: See `THIRD_PARTY_NOTICES.md` for all attributions

**Usage**: Contact the project maintainer for licensing terms

---

## 🙏 Acknowledgments

- **DJI RoboMaster**: Original firmware design and protocols
- **ST Microelectronics**: STM32 HAL/LL drivers and CMSIS implementation
- **ARM**: CMSIS Core and RTX RTOS
- **EasyFlash**: Embedded flash filesystem by armink

---

## 📮 Contact

For questions about this reconstruction project, refer to the project documentation or open an issue in the repository.

**Build status**: ![Tests: 33/33 passing](https://img.shields.io/badge/tests-33%2F33%20passing-brightgreen) ![ARM: 6/6 targets](https://img.shields.io/badge/ARM%20targets-6%2F6-blue)
