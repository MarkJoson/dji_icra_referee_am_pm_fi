#!/usr/bin/env bash
# Cross-build the SIL and board images (FI / AM / PM) via CMake presets.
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
# Each preset writes both images, binaries and maps to build/<preset>/ and runs the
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

for module in fi am pm; do
    preset="arm-${module}"
    cmake --preset "$preset" \
        -DRM_ARM_CC:FILEPATH="$(command -v "$CC")" \
        -DCMAKE_SIZE:FILEPATH="$(command -v "$SIZE")" \
        -DCMAKE_OBJCOPY:FILEPATH="$(command -v "$OBJCOPY")"
    cmake --build --preset "$preset"

    for image in "rm_${module}" "rm_${module}_board"; do
        for extension in elf bin map; do
            file="build/${preset}/${image}.${extension}"
            if [[ ! -s "$file" ]]; then
                echo "error: missing or empty firmware artefact: $file" >&2
                exit 1
            fi
        done
        "$SIZE" "build/${preset}/${image}.elf"
    done
done

echo "ARM build complete: six images under build/arm-{fi,am,pm}/"
