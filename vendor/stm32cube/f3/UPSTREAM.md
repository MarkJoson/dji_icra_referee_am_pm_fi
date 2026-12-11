# STM32CubeF3 — HAL driver and CMSIS

Provenance record for `vendor/stm32cube/f3`.

| Field | Value |
|---|---|
| Component ID (`vendor.lock`) | `stm32cube-f3` |
| Upstream repository | https://github.com/STMicroelectronics/STM32CubeF3.git |
| Upstream ref | tag `v1.12.0` |
| Upstream commit | `928cd199ed63e79a26130fc5fb4c4bfc69bac9ba` |
| Fetch date | 2026-12-03 |
| Vendor path | `vendor/stm32cube/f3` |
| License (SPDX) | `BSD-3-Clause AND Apache-2.0` |

At this tag `Drivers/STM32F3xx_HAL_Driver` and
`Drivers/CMSIS/Device/ST/STM32F3xx` are git submodules (mode 160000), not
in-tree directories. Their commits are pinned by the superproject tree:

| Submodule path | Upstream | Commit |
|---|---|---|
| `Drivers/STM32F3xx_HAL_Driver` | https://github.com/STMicroelectronics/stm32f3xx_hal_driver.git | `664a3bd898dc001d253a47c3e058d4f053cc4da5` |
| `Drivers/CMSIS/Device/ST/STM32F3xx` | https://github.com/STMicroelectronics/cmsis_device_f3.git | `402c039a0a6d73c31303a05e6a1d6b8b59474fa1` |

`Drivers/CMSIS/Include` is an in-tree directory of the superproject at the
commit above.

## Fetch commands

```sh
git clone --filter=blob:none --sparse https://github.com/STMicroelectronics/STM32CubeF3.git
cd STM32CubeF3
git sparse-checkout set Drivers/CMSIS/Include
git checkout --detach 928cd199ed63e79a26130fc5fb4c4bfc69bac9ba

# HAL driver submodule (commit taken from the superproject gitlink)
git clone --filter=blob:none --sparse https://github.com/STMicroelectronics/stm32f3xx_hal_driver.git
cd stm32f3xx_hal_driver
git sparse-checkout set Inc Src
git checkout --detach 664a3bd898dc001d253a47c3e058d4f053cc4da5

# CMSIS device submodule
git clone --filter=blob:none --sparse https://github.com/STMicroelectronics/cmsis_device_f3.git
cd cmsis_device_f3
git sparse-checkout set Include Source
git checkout --detach 402c039a0a6d73c31303a05e6a1d6b8b59474fa1
```

## Copied files (257 files)

| Vendor path | Files | Source |
|---|---|---|
| `LICENSE.md` | 1 | superproject root |
| `Drivers/CMSIS/Include/*.h` | 21 | superproject `Drivers/CMSIS/Include` |
| `Drivers/CMSIS/LICENSE.txt` | 1 | superproject `Drivers/CMSIS/LICENSE.txt` |
| `Drivers/STM32F3xx_HAL_Driver/Inc/*.h` | 84 | HAL submodule `Inc` |
| `Drivers/STM32F3xx_HAL_Driver/Src/*.c` | 75 | HAL submodule `Src` |
| `Drivers/STM32F3xx_HAL_Driver/LICENSE.md` | 1 | HAL submodule root |
| `Drivers/CMSIS/Device/ST/STM32F3xx/Include/*.h` | 16 | CMSIS device submodule `Include` |
| `Drivers/CMSIS/Device/ST/STM32F3xx/Source/Templates/**` | 57 | CMSIS device submodule `Source/Templates` |
| `Drivers/CMSIS/Device/ST/STM32F3xx/LICENSE.md` | 1 | CMSIS device submodule root |

`Source/Templates/**` includes `system_stm32f3xx.c` plus ARM, GCC and IAR
startup/linker templates.

## Excluded

All other upstream paths, including `Middlewares/`, `Projects/`, `Utilities/`,
`Documentation/`, `Drivers/BSP/`, `.github/`, `_htmresc/`, release notes and
package metadata (`package.xml`, `sbom_cdx.json`).

## License files

- `Drivers/STM32F3xx_HAL_Driver/LICENSE.md` — BSD-3-Clause (full text).
- `Drivers/CMSIS/Device/ST/STM32F3xx/LICENSE.md` — Apache-2.0 (full text).
- `Drivers/CMSIS/LICENSE.txt` — Apache-2.0 (full text), from the superproject.
- `LICENSE.md` — upstream package attribution table: CMSIS Apache-2.0,
  CMSIS Device Apache-2.0, STM32F3 HAL BSD-3-Clause.
- `Drivers/CMSIS/Include/*.h` carry per-file `SPDX-License-Identifier:
  Apache-2.0` notices.

## Integrity

`SHA256SUMS` lists every file in the table above (257 entries) and excludes
this `UPSTREAM.md` and `SHA256SUMS` itself.

- Manifest SHA-256 (hash of `SHA256SUMS`): `459e1d25df6133f0a2ff3e775091c35c55d0a8eeaf034d3b074b68663133d86f`
- Verify with: `(cd vendor/stm32cube/f3 && sha256sum -c SHA256SUMS)`
