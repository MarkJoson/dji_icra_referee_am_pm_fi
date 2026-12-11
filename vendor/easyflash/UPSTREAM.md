# EasyFlash

Provenance record for `vendor/easyflash`.

| Field | Value |
|---|---|
| Component ID (`vendor.lock`) | `easyflash` |
| Upstream repository | https://github.com/armink/EasyFlash.git |
| Upstream ref | tag `4.0.0` |
| Upstream commit | `e8483594f3cd0f0f02d239d3466e3c4fb6256e84` |
| Fetch date | 2026-12-03 |
| Vendor path | `vendor/easyflash` |
| License (SPDX) | `MIT` |

## Fetch commands

```sh
git clone --filter=blob:none --sparse https://github.com/armink/EasyFlash.git
cd EasyFlash
git sparse-checkout set easyflash/src easyflash/inc easyflash/port
git checkout --detach e8483594f3cd0f0f02d239d3466e3c4fb6256e84
```

## Copied files (11 files)

| Vendor path | Files | Source |
|---|---|---|
| `src/*.c` | 7 | `easyflash/src` |
| `inc/*.h` | 2 | `easyflash/inc` |
| `port/*.c` | 1 | `easyflash/port` |
| `LICENSE` | 1 | repository root |

The `easyflash/` prefix is stripped; the component root maps to the upstream
`easyflash/` directory.

## Excluded

`easyflash/plugins/`, `demo/`, `docs/`, `README.md` and repository metadata.
Plugins (including the types plugin) were not requested and are not vendored.

## License files

- `LICENSE` — MIT (full text).
- Copyright (c) 2014-2019 Armink (armink.ztl@gmail.com).

## Integrity

`SHA256SUMS` lists every file in the table above (11 entries) and excludes
this `UPSTREAM.md` and `SHA256SUMS` itself.

- Manifest SHA-256 (hash of `SHA256SUMS`): `a18109ea0af8812925ed866e0288d9a723ff14bf35cb2609f4fde2c38184f74a`
- Verify with: `(cd vendor/easyflash && sha256sum -c SHA256SUMS)`
