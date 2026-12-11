# CMSIS-RTX 4 (RTX4)

Provenance record for `vendor/cmsis-rtx`.

| Field | Value |
|---|---|
| Component ID (`vendor.lock`) | `cmsis-rtx` |
| Upstream repository | https://github.com/ARM-software/CMSIS_5.git |
| Upstream ref | tag `5.9.0` |
| Upstream commit | `2b7495b8535bdcb306dac29b9ded4cfb679d7e5c` |
| Fetch date | 2026-12-03 |
| Vendor path | `vendor/cmsis-rtx` |
| License (SPDX) | `Apache-2.0` |

The CMSIS_5 5.9.0 `CMSIS/RTOS/RTX` directory is CMSIS-RTOS RTX4. Its contents
are vendored at this component root (the `CMSIS/RTOS/RTX/` prefix is stripped).

## Fetch commands

```sh
git clone --filter=blob:none --sparse https://github.com/ARM-software/CMSIS_5.git
cd CMSIS_5
git sparse-checkout set CMSIS/RTOS/RTX
git checkout --detach 2b7495b8535bdcb306dac29b9ded4cfb679d7e5c
```

## Copied files (61 files)

| Vendor path | Files | Source |
|---|---|---|
| `INC/**` | 2 | `CMSIS/RTOS/RTX/INC` |
| `LIB/**` | 1 | `CMSIS/RTOS/RTX/LIB` (`fetch_libs.sh`; not executed) |
| `SRC/**` | 47 | `CMSIS/RTOS/RTX/SRC` |
| `Templates/**` | 1 | `CMSIS/RTOS/RTX/Templates` |
| `UserCodeTemplates/**` | 9 | `CMSIS/RTOS/RTX/UserCodeTemplates` |
| `LICENSE.txt` | 1 | CMSIS_5 repository root |

`LIB/` contains only the upstream helper script; no prebuilt libraries were
downloaded or vendored.

## Excluded

The remainder of CMSIS_5, including `CMSIS/Core`, `CMSIS/DSP`, `CMSIS/RTOS2`,
`CMSIS/Driver`, `Device/`, documentation, and CI metadata.

## License files

- `LICENSE.txt` — Apache-2.0 (full text), copied from the CMSIS_5 root.
- RTX sources carry `SPDX-License-Identifier: Apache-2.0` notices
  (Copyright (c) 1999-2009 KEIL, 2009-2017 ARM Germany GmbH).

## Integrity

`SHA256SUMS` lists every file in the table above (61 entries) and excludes
this `UPSTREAM.md` and `SHA256SUMS` itself.

- Manifest SHA-256 (hash of `SHA256SUMS`): `5df1d768306991bc29990274f630667510adadc47877595ab964b8f5a7480444`
- Verify with: `(cd vendor/cmsis-rtx && sha256sum -c SHA256SUMS)`
