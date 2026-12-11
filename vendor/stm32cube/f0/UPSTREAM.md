# STM32CubeF0 — HAL driver and CMSIS

Provenance record for `vendor/stm32cube/f0`.

| Field | Value |
|---|---|
| Component ID (`vendor.lock`) | `stm32cube-f0` |
| Upstream repository | https://github.com/STMicroelectronics/STM32CubeF0.git |
| Upstream ref | tag `v1.12.0` |
| Upstream commit | `693b250128d3505fe0ecf00c6271e2fa1d38f74f` |
| Fetch date | 2026-12-03 |
| Vendor path | `vendor/stm32cube/f0` |
| License (SPDX) | `BSD-3-Clause AND Apache-2.0` |

At this tag `Drivers/STM32F0xx_HAL_Driver` and
`Drivers/CMSIS/Device/ST/STM32F0xx` are git submodules (mode 160000), not
in-tree directories. Their commits are pinned by the superproject tree:

| Submodule path | Upstream | Commit |
|---|---|---|
| `Drivers/STM32F0xx_HAL_Driver` | https://github.com/STMicroelectronics/stm32f0xx_hal_driver.git | `524eba1a193e76e16d5a7c250468c5e0ee719df5` |
| `Drivers/CMSIS/Device/ST/STM32F0xx` | https://github.com/STMicroelectronics/cmsis_device_f0.git | `f6fbbfcdc80797779a7a1eec87f1002516ef0483` |

`Drivers/CMSIS/Include` is an in-tree directory of the superproject at the
commit above.

## Fetch commands

```sh
git clone --filter=blob:none --sparse https://github.com/STMicroelectronics/STM32CubeF0.git
cd STM32CubeF0
git sparse-checkout set Drivers/CMSIS/Include
git checkout --detach 693b250128d3505fe0ecf00c6271e2fa1d38f74f

# HAL driver submodule (commit taken from the superproject gitlink)
git clone --filter=blob:none --sparse https://github.com/STMicroelectronics/stm32f0xx_hal_driver.git
cd stm32f0xx_hal_driver
git sparse-checkout set Inc Src
git checkout --detach 524eba1a193e76e16d5a7c250468c5e0ee719df5

# CMSIS device submodule
git clone --filter=blob:none --sparse https://github.com/STMicroelectronics/cmsis_device_f0.git
cd cmsis_device_f0
git sparse-checkout set Include Source
git checkout --detach f6fbbfcdc80797779a7a1eec87f1002516ef0483
```

## Copied files (246 files)

| Vendor path | Files | Source |
|---|---|---|
| `LICENSE.md` | 1 | superproject root |
| `Drivers/CMSIS/Include/*.h` | 21 | superproject `Drivers/CMSIS/Include` |
| `Drivers/CMSIS/LICENSE.txt` | 1 | superproject `Drivers/CMSIS/LICENSE.txt` |
| `Drivers/STM32F0xx_HAL_Driver/Inc/*.h` | 72 | HAL submodule `Inc` |
| `Drivers/STM32F0xx_HAL_Driver/Src/*.c` | 64 | HAL submodule `Src` |
| `Drivers/STM32F0xx_HAL_Driver/LICENSE.md` | 1 | HAL submodule root |
| `Drivers/CMSIS/Device/ST/STM32F0xx/Include/*.h` | 18 | CMSIS device submodule `Include` |
| `Drivers/CMSIS/Device/ST/STM32F0xx/Source/Templates/**` | 67 | CMSIS device submodule `Source/Templates` |
| `Drivers/CMSIS/Device/ST/STM32F0xx/LICENSE.md` | 1 | CMSIS device submodule root |

`Source/Templates/**` includes `system_stm32f0xx.c` plus ARM, GCC and IAR
startup/linker templates.

## Excluded

All other upstream paths, including `Middlewares/`, `Projects/`, `Utilities/`,
`Documentation/`, `Drivers/BSP/`, `.github/`, `_htmresc/`, release notes and
package metadata (`package.xml`, `sbom_cdx.json`).

## License files

- `Drivers/STM32F0xx_HAL_Driver/LICENSE.md` — BSD-3-Clause (full text).
- `Drivers/CMSIS/Device/ST/STM32F0xx/LICENSE.md` — Apache-2.0 (full text).
- `Drivers/CMSIS/LICENSE.txt` — Apache-2.0 (full text), from the superproject.
- `LICENSE.md` — upstream package attribution table: CMSIS Apache-2.0,
  CMSIS Device Apache-2.0, STM32F0 HAL BSD-3-Clause.
- `Drivers/CMSIS/Include/*.h` carry per-file `SPDX-License-Identifier:
  Apache-2.0` notices.

## Integrity

`SHA256SUMS` lists every file in the table above (246 entries) and excludes
this `UPSTREAM.md` and `SHA256SUMS` itself.

- Manifest SHA-256 (hash of `SHA256SUMS`): `6116ba5ffdf5b9aaf77d04c82a6e07c2bd7d22e13f1f1fac80fcdbdcf332b936`
- Verify with: `(cd vendor/stm32cube/f0 && sha256sum -c SHA256SUMS)`
