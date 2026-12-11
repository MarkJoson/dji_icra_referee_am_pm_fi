# Third-Party Notices

This project vendors the following third-party firmware components under
`firmware/vendor/`. Only the paths listed in `vendor.lock` and in each
component's `UPSTREAM.md` are incorporated. Upstream packages contain other
components (BSPs, middleware, demos, projects) that are **not** vendored and
are not covered by this notice.

All vendored upstream files are unmodified. Upstream `LICENSE`/`COPYING`
files are retained next to the sources. Per-file `SHA256SUMS` manifests and
the pins in `vendor.lock` record exactly what was incorporated.

## Components

| Component | Upstream | Ref | Commit | License | Vendored path |
|---|---|---|---|---|---|
| STM32CubeF0 HAL + CMSIS | https://github.com/STMicroelectronics/STM32CubeF0.git | v1.12.0 | `693b250128d3505fe0ecf00c6271e2fa1d38f74f` | BSD-3-Clause AND Apache-2.0 | `vendor/stm32cube/f0` |
| STM32CubeF3 HAL + CMSIS | https://github.com/STMicroelectronics/STM32CubeF3.git | v1.12.0 | `928cd199ed63e79a26130fc5fb4c4bfc69bac9ba` | BSD-3-Clause AND Apache-2.0 | `vendor/stm32cube/f3` |
| STM32CubeF4 HAL + CMSIS | https://github.com/STMicroelectronics/STM32CubeF4.git | v1.29.0 | `94895b5f5f42522741f49d902ad9b8af32ded191` | BSD-3-Clause AND Apache-2.0 | `vendor/stm32cube/f4` |
| CMSIS-RTX 4 (RTX4) | https://github.com/ARM-software/CMSIS_5.git | 5.9.0 | `2b7495b8535bdcb306dac29b9ded4cfb679d7e5c` | Apache-2.0 | `vendor/cmsis-rtx` |
| CMSIS Core headers | https://github.com/ARM-software/CMSIS_5.git | 5.9.0 | `2b7495b8535bdcb306dac29b9ded4cfb679d7e5c` | Apache-2.0 | `vendor/cmsis-core` |
| EasyFlash | https://github.com/armink/EasyFlash.git | 4.0.0 | `e8483594f3cd0f0f02d239d3466e3c4fb6256e84` | MIT | `vendor/easyflash` |

The STM32Cube HAL driver and CMSIS device trees are git submodules at the
tagged commits above; their exact commits are recorded in each
`vendor/stm32cube/f*/UPSTREAM.md` and pinned transitively by the recorded
superproject commit.

## Copyright notices

- **STM32F0 HAL / STM32F3 HAL**: Copyright 2016 STMicroelectronics.
- **STM32F4 HAL**: Copyright 2017 STMicroelectronics.
- **STM32 CMSIS device headers**: Copyright ARM Limited and STMicroelectronics;
  see the copyright headers in the individual files.
- **CMSIS Core headers**: Copyright (c) 2009-2020 Arm Limited.
- **CMSIS-RTX 4**: Copyright (c) 1999-2009 KEIL, 2009-2017 ARM Germany GmbH.
- **EasyFlash**: Copyright (c) 2014-2019 Armink (armink.ztl@gmail.com).

## License texts

### BSD-3-Clause (STM32 HAL drivers)

Applicable to the contents of `vendor/stm32cube/f0/Drivers/STM32F0xx_HAL_Driver`,
`vendor/stm32cube/f3/Drivers/STM32F3xx_HAL_Driver`, and
`vendor/stm32cube/f4/Drivers/STM32F4xx_HAL_Driver`.

```text
Copyright 2016 STMicroelectronics. (STM32F0/F3 HAL)
Copyright 2017 STMicroelectronics. (STM32F4 HAL)
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
this list of conditions and the following disclaimer in the documentation and/or
other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its contributors
may be used to endorse or promote products derived from this software without
specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

The unmodified upstream copies are at
`vendor/stm32cube/f0/Drivers/STM32F0xx_HAL_Driver/LICENSE.md`,
`vendor/stm32cube/f3/Drivers/STM32F3xx_HAL_Driver/LICENSE.md`, and
`vendor/stm32cube/f4/Drivers/STM32F4xx_HAL_Driver/LICENSE.md`.

### Apache-2.0 (CMSIS core headers, CMSIS device headers, CMSIS-RTX 4)

Applicable to `vendor/cmsis-core`, `vendor/cmsis-rtx`, and the CMSIS portions
of `vendor/stm32cube/f0|f3|f4`.

```text
Licensed under the Apache License, Version 2.0 (the "License");
you may not use these files except in compliance with the License.
You may obtain a copy of the License at

    http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
```

The complete, unmodified Apache-2.0 text is vendored at:

- `vendor/cmsis-core/LICENSE.txt` (CMSIS_5 5.9.0)
- `vendor/cmsis-rtx/LICENSE.txt` (CMSIS_5 5.9.0)
- `vendor/stm32cube/f0/Drivers/CMSIS/LICENSE.txt`
- `vendor/stm32cube/f0/Drivers/CMSIS/Device/ST/STM32F0xx/LICENSE.md`
- `vendor/stm32cube/f3/Drivers/CMSIS/LICENSE.txt`
- `vendor/stm32cube/f3/Drivers/CMSIS/Device/ST/STM32F3xx/LICENSE.md`
- `vendor/stm32cube/f4/Drivers/CMSIS/LICENSE.txt`
- `vendor/stm32cube/f4/Drivers/CMSIS/Device/ST/STM32F4xx/LICENSE.md`

Individual CMSIS source and header files also carry their own copyright and
`SPDX-License-Identifier: Apache-2.0` notices, which are retained unchanged.

### MIT (EasyFlash)

Applicable to `vendor/easyflash` (`src/`, `inc/`, `port/`).

```text
The MIT License (MIT)

Copyright (c) 2014-2019 Armink (armink.ztl@gmail.com)

Permission is hereby granted, free of charge, to any person obtaining
a copy of this software and associated documentation files (the
'Software'), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be
included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED 'AS IS', WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

The unmodified upstream copy is at `vendor/easyflash/LICENSE`.

## Integrity and reproduction

- Per-component file hashes: `vendor/<component>/SHA256SUMS`.
- Pinned identities and manifest hashes: `firmware/vendor.lock`.
- Fetch recipe: `firmware/tools/fetch_vendor.sh` (network required; `--check`
  verifies an existing tree without network).
- Provenance per component: `vendor/<component>/UPSTREAM.md`.

The STM32Cube package `LICENSE.md` files at `vendor/stm32cube/f0|f3|f4/`
contain upstream attribution tables that also mention components not included
in this vendor tree (BSPs, middleware, projects); those components are not
vendored here.
