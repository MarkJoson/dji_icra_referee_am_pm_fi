# STM32CubeF4 — HAL driver and CMSIS

Provenance record for `vendor/stm32cube/f4`.

| Field | Value |
|---|---|
| Component ID (`vendor.lock`) | `stm32cube-f4` |
| Upstream repository | https://github.com/STMicroelectronics/STM32CubeF4.git |
| Upstream ref | tag `v1.29.0` |
| Upstream commit | `94895b5f5f42522741f49d902ad9b8af32ded191` |
| Fetch date | 2026-12-03 |
| Vendor path | `vendor/stm32cube/f4` |
| License (SPDX) | `BSD-3-Clause AND Apache-2.0` |

At this tag `Drivers/STM32F4xx_HAL_Driver` and
`Drivers/CMSIS/Device/ST/STM32F4xx` are git submodules (mode 160000), not
in-tree directories. Their commits are pinned by the superproject tree:

| Submodule path | Upstream | Commit |
|---|---|---|
| `Drivers/STM32F4xx_HAL_Driver` | https://github.com/STMicroelectronics/stm32f4xx_hal_driver.git | `6ef30cf0ef6cc29ad518f37b9e6de89b6b815f90` |
| `Drivers/CMSIS/Device/ST/STM32F4xx` | https://github.com/STMicroelectronics/cmsis_device_f4.git | `8c79dcf2f1d866d139a5d66240083ae6194b6dd1` |

`Drivers/CMSIS/Include` is an in-tree directory of the superproject at the
commit above.

## Fetch commands

```sh
git clone --filter=blob:none --sparse https://github.com/STMicroelectronics/STM32CubeF4.git
cd STM32CubeF4
git sparse-checkout set Drivers/CMSIS/Include
git checkout --detach 94895b5f5f42522741f49d902ad9b8af32ded191

# HAL driver submodule (commit taken from the superproject gitlink)
git clone --filter=blob:none --sparse https://github.com/STMicroelectronics/stm32f4xx_hal_driver.git
cd stm32f4xx_hal_driver
git sparse-checkout set Inc Src
git checkout --detach 6ef30cf0ef6cc29ad518f37b9e6de89b6b815f90

# CMSIS device submodule
git clone --filter=blob:none --sparse https://github.com/STMicroelectronics/cmsis_device_f4.git
cd cmsis_device_f4
git sparse-checkout set Include Source
git checkout --detach 8c79dcf2f1d866d139a5d66240083ae6194b6dd1
```

## Copied files (373 files)

| Vendor path | Files | Source |
|---|---|---|
| `LICENSE.md` | 1 | superproject root |
| `Drivers/CMSIS/Include/*.h` | 30 | superproject `Drivers/CMSIS/Include` |
| `Drivers/CMSIS/LICENSE.txt` | 1 | superproject `Drivers/CMSIS/LICENSE.txt` |
| `Drivers/STM32F4xx_HAL_Driver/Inc/*.h` | 102 | HAL submodule `Inc` |
| `Drivers/STM32F4xx_HAL_Driver/Src/*.c` | 96 | HAL submodule `Src` |
| `Drivers/STM32F4xx_HAL_Driver/LICENSE.md` | 1 | HAL submodule root |
| `Drivers/CMSIS/Device/ST/STM32F4xx/Include/*.h` | 25 | CMSIS device submodule `Include` |
| `Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/**` | 116 | CMSIS device submodule `Source/Templates` |
| `Drivers/CMSIS/Device/ST/STM32F4xx/LICENSE.md` | 1 | CMSIS device submodule root |

`Source/Templates/**` includes `system_stm32f4xx.c` plus ARM, GCC and IAR
startup/linker templates.

## Excluded

All other upstream paths, including `Middlewares/`, `Projects/`, `Utilities/`,
`Documentation/`, `Drivers/BSP/`, `.github/`, `_htmresc/`, release notes and
package metadata (`package.xml`, `sbom_cdx.json`).

## License files

- `Drivers/STM32F4xx_HAL_Driver/LICENSE.md` — BSD-3-Clause (full text).
- `Drivers/CMSIS/Device/ST/STM32F4xx/LICENSE.md` — Apache-2.0 (full text).
- `Drivers/CMSIS/LICENSE.txt` — Apache-2.0 (full text), from the superproject.
- `LICENSE.md` — upstream package attribution table: CMSIS Apache-2.0,
  CMSIS Device Apache-2.0, STM32F4 HAL BSD-3-Clause.
- `Drivers/CMSIS/Include/*.h` carry per-file `SPDX-License-Identifier:
  Apache-2.0` notices.

## Integrity

`SHA256SUMS` lists every file in the table above (373 entries) and excludes
this `UPSTREAM.md` and `SHA256SUMS` itself.

- Manifest SHA-256 (hash of `SHA256SUMS`): `67230eea1c06d4e5d293eb30eceaefb95dc004bd1f85bfceb6896499127f63a7`
- Verify with: `(cd vendor/stm32cube/f4 && sha256sum -c SHA256SUMS)`
