#!/usr/bin/env bash
# Cross-build the three ARM firmware images (FI / AM / PM) via CMake presets.
#
# Usage:
#   tools/build_arm.sh
#
# Toolchain discovery, in order:
#   1. $ARM_TOOLCHAIN_ROOT/bin/arm-none-eabi-gcc (an extracted toolchain, as
#      used by the legacy firmware build).
#   2. arm-none-eabi-gcc on $PATH (e.g. the distro gcc-arm-none-eabi package).
#
# Optional overrides: ARM_CC, ARM_SIZE, ARM_OBJCOPY.
#
# Each preset writes its image, binary and map to build/<preset>/ and runs the
# per-project size-budget gate (Flash/RAM limits declared in the project
# CMakeLists.txt); an over-budget image fails the build (RM_STRICT_SIZES).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

# 1. Toolchain discovery -----------------------------------------------------
if [[ -n "${ARM_TOOLCHAIN_ROOT:-}" && -x "${ARM_TOOLCHAIN_ROOT}/bin/arm-none-eabi-gcc" ]]; then
    export PATH="${ARM_TOOLCHAIN_ROOT}/bin:${PATH}"
fi

CC="${ARM_CC:-arm-none-eabi-gcc}"
SIZE="${ARM_SIZE:-arm-none-eabi-size}"
OBJCOPY="${ARM_OBJCOPY:-arm-none-eabi-objcopy}"

if ! command -v "$CC" >/dev/null 2>&1; then
    echo "error: ARM toolchain not found ('$CC' is not on PATH)." >&2
    echo "       Install gcc-arm-none-eabi, or set ARM_TOOLCHAIN_ROOT to an" >&2
    echo "       extracted arm-none-eabi toolchain (the one containing bin/$CC)." >&2
    exit 2
fi
if ! command -v "$SIZE" >/dev/null 2>&1 || ! command -v "$OBJCOPY" >/dev/null 2>&1; then
    echo "error: '$SIZE' and/or '$OBJCOPY' not found next to '$CC'." >&2
    exit 2
fi

echo "ARM toolchain: $("$CC" --version | head -n1)"

# 2. Preset -> expected ELF name --------------------------------------------
PRESETS=(arm-fi arm-am arm-pm)
declare -A ELF=(
    [arm-fi]="rm_fi.elf"
    [arm-am]="rm_am.elf"
    [arm-pm]="rm_pm.elf"
)

# 3. Configure + build + size-report each image ------------------------------
status=0
for preset in "${PRESETS[@]}"; do
    bin_dir="build/${preset}"
    elf="${bin_dir}/${ELF[$preset]}"

    echo
    echo "============================================================"
    echo "== ${preset} (-> ${elf})"
    echo "============================================================"

    cmake --preset "${preset}"
    cmake --build --preset "${preset}"

    if [[ ! -f "$elf" ]]; then
        echo "error: expected image '${elf}' was not produced" >&2
        status=1
        continue
    fi

    echo "---- size: ${elf} ----"
    "$SIZE" "$elf"
    if [[ -f "${elf%.elf}.bin" ]]; then
        echo "bin: ${elf%.elf}.bin ($(stat -c '%s' "${elf%.elf}.bin") bytes)"
    else
        echo "error: expected binary '${elf%.elf}.bin' was not produced" >&2
        status=1
    fi
    if [[ -f "${elf%.elf}.map" ]]; then
        echo "map: ${elf%.elf}.map"
    fi
done

echo
if [[ $status -ne 0 ]]; then
    echo "ARM build FAILED" >&2
    exit $status
fi

echo "ARM build complete: ${PRESETS[*]}"
echo "Artifacts under: ${ROOT}/build/{arm-fi,arm-am,arm-pm}/"
