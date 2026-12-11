# CMSIS Core headers

Provenance record for `vendor/cmsis-core`.

| Field | Value |
|---|---|
| Component ID (`vendor.lock`) | `cmsis-core` |
| Upstream repository | https://github.com/ARM-software/CMSIS_5.git |
| Upstream ref | tag `5.9.0` |
| Upstream commit | `2b7495b8535bdcb306dac29b9ded4cfb679d7e5c` |
| Fetch date | 2026-12-03 |
| Vendor path | `vendor/cmsis-core` |
| License (SPDX) | `Apache-2.0` |

## Fetch commands

```sh
git clone --filter=blob:none --sparse https://github.com/ARM-software/CMSIS_5.git
cd CMSIS_5
git sparse-checkout set CMSIS/Core/Include
git checkout --detach 2b7495b8535bdcb306dac29b9ded4cfb679d7e5c
```

## Copied files (31 files)

| Vendor path | Files | Source |
|---|---|---|
| `*.h` (CMSIS Core headers) | 30 | `CMSIS/Core/Include/*.h` |
| `LICENSE.txt` | 1 | CMSIS_5 repository root |

The headers include the Cortex-M core access headers (`core_cm0.h` through
`core_cm85.h`, `core_sc000.h`, `core_sc300.h`, `core_starmc1.h`) and the
compiler/MPU/PMU/CMSIS-version support headers.

Note: `vendor/stm32cube/f0|f3|f4/Drivers/CMSIS/Include` are separate copies
pinned by the respective STM32Cube tags and are not replaced by this tree.

## Excluded

The remainder of CMSIS_5, including device headers, DSP, RTOS, driver
templates, documentation, and CI metadata.

## License files

- `LICENSE.txt` — Apache-2.0 (full text), copied from the CMSIS_5 root.
- Every header carries a per-file `SPDX-License-Identifier: Apache-2.0`
  notice (Copyright (c) 2009-2020 Arm Limited).

## Integrity

`SHA256SUMS` lists every file in the table above (31 entries) and excludes
this `UPSTREAM.md` and `SHA256SUMS` itself.

- Manifest SHA-256 (hash of `SHA256SUMS`): `4a8c9d7721493edf7adcb77ba027b8f7aaa522ac1b22b1147405ef76a8e45679`
- Verify with: `(cd vendor/cmsis-core && sha256sum -c SHA256SUMS)`
