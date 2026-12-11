# AM / FI / PM 功能重建 — 框架供应链与复用边界

状态：设计配套清单（2026-12-03）
上位文档：`docs/ARCHITECTURE.md`
关联：`docs/adr/0001-framework-boundary.md`、`docs/TRACEABILITY.md`、`docs/MIGRATION_PLAN.md`

---

## 0. 结论

0. **复用优先**：能直接用成熟实现就不自己写；许可证不再是阻碍——若复用 GPL 代码，整包按 **GPL-3.0** 发布即可。只有“没有兼容实现”或“移植成本高于重写”时才净室重写。
1. **硬件底层优先使用与原厂同源的官方 STM32 SPL**（AM/FI/PM 原厂就是 SPL）：寄存器序列最接近原固件，bug 风险最低；SPL 覆盖不足时再用官方 STM32Cube HAL/LL。两者都在 `rm_hal` 适配层内，行为以寄存器轨迹为准。
2. **RTOS 直接使用 ARM CMSIS-RTX**：AM/PM 以 RTX4（CMSIS_5 中的原厂同源版本）为保真基线，RTX5 作为后续可选升级；FI 不使用 RTOS。
3. **持久化直接使用 EasyFlash 4.0.0**：与 PM 原厂同版本、同格式；不自行重写磨损均衡。
4. **FFT 优先复用 CMSIS-DSP**：若 `arm_rfft_fast_f32` 与参考输出逐值/容差一致就直接用；不一致再考虑复刻参考算法。
5. **DJI 协议栈、命令 handler、业务域、板级逻辑**：没有可直接替代的开源实现；以反编译参考为语义源，逐函数等价移植/重构，差分验证。不是“从零猜”。
6. **GPL 仓库可以直接用，但整包要 GPL-3.0**：`RoboMaster/RoboRTS-Firmware`（GPL-3.0-or-later）、`libopencm3`（GPL-3.0）可作为代码来源；采用即意味着本项目以 GPL-3.0 发布。注意 RoboRTS 是 STM32F407 平台，能直接跑在 AM/FI/PM 上的部分有限。
7. **RTX/RTOS、EasyFlash、SPL/HAL/LL 都要做“适配层 + 寄存器轨迹等价”**：直接复用不等于直接信任；每类外设都要证明与原厂行为一致。
8. **“很多仓库可以直接用”成立，但要看硬件匹配**：标准组件（HAL/SPL/CMSIS/RTOS/EF/测试工具）可直接用；同类固件仓库多为 GPL 且 MCU 不同，能搬的是通用组件与架构，协议/业务仍需移植。

---

## 1. 供应链分类

| 代号 | 含义 | 允许的操作 | 例子 |
|---|---|---|---|
| **V** | Vendor，直接复用 | 原样放入 `vendor/`，不改源码；只写配置/MSP/适配 | STM32Cube HAL/LL、CMSIS Device、CMSIS-RTX、EasyFlash |
| **A** | Adapter，适配 | 在 `hal/`/`osal/` 写薄封装，把 vendor API 转成 `rm_*` 接口 | `rm_hal_can` → `HAL_CAN_*`/`LL_CAN_*`；`rm_osal_task` → RTX |
| **R** | Reimplement，等价移植/重构 | 以参考/规范为语义源重写；可借鉴成熟实现，但不复制不可用/不匹配的第三方代码 | DJI 协议、命令 handler、AM/FI/PM 业务域 |
| **X** | Reference only，仅参考 | 可阅读、可对照行为；不得复制代码、不得链接 | RoboRTS-Firmware、libopencm3 |
| **T** | Tool，构建/测试工具 | 不进入固件二进制；按工具许可证使用 | GCC ARM、QEMU、Renode、Unity/CMocka、clang-tidy |

判定规则：

0. **复用优先**：只要有兼容的成熟实现，优先直接用；许可证不构成阻碍——采用 GPL 代码时整包按 GPL-3.0 发布。重写只在“无兼容实现 / 移植成本更高 / 行为必须自定义”时采用。
1. **V**：标准、体量大、兼容性关键、许可证宽松（MIT/BSD/Apache）或项目可接受 GPL。
2. **A**：vendor 有 API/类型/状态机，但业务不应直接依赖；适配层负责隔离、mock、错误映射。
3. **R**：协议/业务/小而关键的原语（CRC、XTEA、ringbuf、event、stimer），或找不到兼容实现。
4. **X**：许可证不可接受（且不愿整包 GPL）、硬件不匹配、或只提供架构启发；代码不得进入 `firmware/`。
5. **T**：只在 host/CI 使用；不链接进固件。

---

## 2. 供应链矩阵

| ID | 组件 | 上游 | 版本策略 | 许可证 | 模式 | 落地位置 | 工作范围 | 验证 / DoD |
|---|---|---|---|---|---|---|---|---|
| SC-01 | CMSIS Core + CMSIS Device F0/F3/F4 | ARM / ST（`STMicroelectronics/cmsis_device_f0/f3/f4`） | 见 §2.1；Phase 0 锁定 commit + SHA256 | Apache-2.0 | V | `firmware/vendor/cmsis/` | 仅 Core 头、Device 头、system 文件、startup 模板 | 编译通过；向量表/启动地址与 §2.2 契约一致 |
| SC-02 | STM32Cube HAL + LL F0/F3/F4 | `STMicroelectronics/STM32CubeF0/F3/F4` 或 `stm32f0xx/3xx/4xx-hal-driver` | 见 §2.1；只取 HAL/LL 子目录 | BSD-3-Clause | V | `firmware/vendor/stm32cube/<family>/` | 所需外设的 HAL/LL 源文件 + 配置头；不取 Middleware/Projects | 编译通过；每个使用的外设有寄存器轨迹测试 |
| SC-02b | STM32 标准外设库 SPL（与原厂同源） | ST 官方 SPL 包（F0/F3/F4）或镜像 | 见 §2.1；Phase 0 锁定 | ST Liberty SW License（需保留声明） | V | `firmware/vendor/stm32-spl/<family>/` | 原厂使用的 SPL 外设驱动；**保真优先** | 寄存器轨迹与反编译参考一致；否则回退 HAL/LL |
| SC-03 | CMSIS-RTX（RTX4）/ CMSIS-RTOS2 + RTX5 | `ARM-software/CMSIS_5`（RTX4）、`ARM-software/CMSIS-RTX`（RTX5） | 见 §2.1 | Apache-2.0 | V | `firmware/vendor/cmsis-rtx/` | RTX4 内核 + 配置；OSAL 适配 | AM/PM 任务优先级/栈/周期与报告一致；调度轨迹通过 |
| SC-04 | EasyFlash | `armink/EasyFlash` | 见 §2.1（4.0.0） | MIT | V | `firmware/vendor/easyflash/` | EF 内核 + 端口层；env key/类型/默认值保持 | 旧 EF 数据可读；掉电注入通过 |
| SC-05 | CMSIS-DSP（可选） | `ARM-software/CMSIS-DSP` | 见 §2.1（条件启用） | Apache-2.0 | V（条件） | `firmware/vendor/cmsis-dsp/` | `arm_rfft_fast_f32` 等 FFT 函数 | 与参考 FFT 输出逐值/声明容差一致；否则退回 R |
| SC-06 | DJI Protocol 栈 | 原厂二进制/反编译报告 | 不适用 | 原厂专有 | R | `firmware/src/common/proto/` | A/B 帧、CRC8/16、XTEA-CBC、地址过滤、池、分发、FI CAN 分片/重组、PM 0xA5 | 三 profile 字节级差分；72 条命令向量 |
| SC-07 | CRC/XTEA/SHA-256 | 协议规范/报告 | 不适用 | 净室 | R | `firmware/src/common/crypto/` | CRC8/16、XTEA-32-CBC、SHA-256（PM Shell） | 标准向量 + 参考逐值 |
| SC-08 | FFT | 参考反编译/算法规范 | 不适用 | 净室或 CMSIS-DSP | R/V | `firmware/src/modules/am/domain/adc_fft.c` | 512 点、32 bin、偏置/缩放 | 参考采样集逐值/容差；否则不用 CMSIS-DSP |
| SC-09 | ringbuf / event / stimer / mempool / log | 无（自研） | 不适用 | 项目许可证 | R | `firmware/src/common/core/` | 静态内存、ISR 安全、有界队列 | 单测 + 压力/并发测试 |
| SC-10 | Board / Domain / App | 无（净室） | 不适用 | 项目许可证 | R | `firmware/src/modules/*` | AM/FI/PM 业务、任务、命令、遥测、参数 | 功能矩阵 100%；SIL/HIL |
| SC-11 | RoboRTS-Firmware | `RoboMaster/RoboRTS-Firmware` | 不锁定（按需取用） | **GPL-3.0-or-later** | V（条件）/X | `vendor/gpl/roborst/` 或仅参考 | 通用组件可移植；BSP/协议组织参考；F407 平台需移植 | 代码审查/许可证扫描；整包 LICENSE=GPL-3.0 |
| SC-12 | libopencm3 | `libopencm3/libopencm3` | 不采用 | **GPL-3.0 / LGPL-3.0（Phase 0 复核）** | X | 不进入仓库/构建 | 仅作寄存器/外设行为参考 | 许可证扫描 |
| SC-13 | FlashDB | `armink/FlashDB` | 未来候选 | Apache-2.0 | X | 不进入当前构建 | 仅评估替代 EF 的可行性 | 不适用 |
| SC-14 | FreeRTOS-Kernel | `FreeRTOS/FreeRTOS-Kernel` | 备选 | MIT | X | 不进入当前构建 | 若 RTX 不适配时的备选 | 不适用 |
| SC-15 | Unity / CMocka | `ThrowTheSwitch/Unity`、`cmocka` | 锁 tag | MIT / Apache-2.0 | T | `firmware/tests/` | host 单测框架 | CI 通过 |
| SC-16 | QEMU / Renode | `qemu/qemu`、`renode/renode` | 系统包或锁版本 | GPL-2.0 / Apache-2.0（待复核） | T | host 工具 | PM 启动冒烟；AM/FI 评估 | smoke 通过 |
| SC-17 | arm-none-eabi-gcc | ARM GNU Toolchain | 锁版本 | GPL-3.0 + runtime exception | T | host 工具 | 三目标交叉编译 | 构建/尺寸报告 |
| SC-18 | clang-tidy / cppcheck | LLVM / cppcheck | 系统包 | Apache-2.0 / GPL-3.0 | T | CI | 静态分析 | 0 blocker |
| SC-19 | stm32-cmake（可选） | `ObKo/stm32-cmake` | 锁 tag | MIT（待复核） | T | `firmware/cmake/` | CMake 工具链辅助 | 可复现构建 |
| SC-20 | RoboRTS 内部组件（protocol/soft_timer/event_mgr/log/cli） | RoboMaster | 不锁定 | GPL-3.0-or-later | V（条件）/X | `vendor/gpl/roborst/` 或仅参考 | 通用组件可移植；protocol 不匹配 | 许可证扫描；整包 LICENSE=GPL-3.0 |

> **重要**：SC-11/SC-12/SC-20 含 GPL/LGPL 条款。若采用 GPL 代码，整包 `LICENSE=GPL-3.0`，代码集中 `vendor/gpl/`；LGPL 单独评估。RoboRTS 中的 EasyFlash 本身是 MIT 上游（SC-04），直接取上游 EasyFlash，不取 RoboRTS 的副本。

### 2.1 初始版本候选（Phase 0 锁定 commit + SHA256）

| 组件 | 上游 | Tag | Commit | 许可证 |
|---|---|---|---|---|
| STM32CubeF0 | `STMicroelectronics/STM32CubeF0` | `v1.12.0` | `693b250128d3505fe0ecf00c6271e2fa1d38f74f` | HAL/LL BSD-3；CMSIS Device Apache-2.0 |
| STM32CubeF3 | `STMicroelectronics/STM32CubeF3` | `v1.12.0` | `928cd199ed63e79a26130fc5fb4c4bfc69bac9ba` | 同上 |
| STM32CubeF4 | `STMicroelectronics/STM32CubeF4` | `v1.29.0` | `94895b5f5f42522741f49d902ad9b8af32ded191` | 同上 |
| CMSIS_5（RTX4） | `ARM-software/CMSIS_5` | `5.9.0` | `2b7495b8535bdcb306dac29b9ded4cfb679d7e5c` | Apache-2.0 |
| CMSIS-RTX（RTX5，可选） | `ARM-software/CMSIS-RTX` | `v5.9.1` | `b566de42a5bf77d8b080f521cefc38ec7c45a3cc` | Apache-2.0 |
| CMSIS-DSP（条件） | `ARM-software/CMSIS-DSP` | `v1.18.0` | `4b6f26593e9d3b24a9bc93b3646a3a859238eae2` | Apache-2.0 |
| EasyFlash | `armink/EasyFlash` | `4.0.0` | `e8483594f3cd0f0f02d239d3466e3c4fb6256e84` | MIT |

说明：

- 上表是 Phase 0 的初始候选；实际锁定前需确认目标器件（F303CB/F042C6/F405RG）在对应 Cube 版本中的支持、HAL/LL 文件变更、许可证文件。
- STM32Cube 是“整包多许可证”；只取 HAL/LL + CMSIS Device 子目录，逐子目录核对 LICENSE，不整包引入。
- EasyFlash 4.0.0 与原厂一致；4.1.0（`7483c7971f6d6a7609b57ae8ee21847b7a6cbfbe`）仅作升级候选，需先做格式/行为回归。
- RTX4 在 CMSIS_5 内；RTX5 是独立仓库。默认 RTX4 保真，RTX5 仅在调度轨迹验证通过后启用。
- **SPL**：F0/F3/F4 分别从 ST 官方 Standard Peripheral Library 包锁定；优先选择与原厂镜像年代接近的版本。SPL 不支持的器件/外设回退 Cube HAL/LL。SPL 是“行为保真优先”的首选，不是长期维护首选。

---

## 3. 底层驱动选型（SPL / HAL / LL）

选型顺序：**SPL（与原厂同源，保真优先）→ Cube HAL/LL（SPL 不支持或需要现代维护）→ 自研（仅当两者都不可用）**。

原则：**HAL 负责初始化/状态机，LL 负责热路径/位级操作**；SPL 若使用则直接对应原厂寄存器序列。三者都在 `hal/` 适配层内部，业务只见 `rm_hal_*`。

下表给出 HAL/LL 的选型；若该外设有可用的 SPL 实现，优先用 SPL，寄存器序列以原厂参考为准。

| 外设 | 主选 | 热路径/补充 | 原厂证据 | 等价性检查 |
|---|---|---|---|---|
| RCC/PLL | `HAL_RCC_OscConfig`/`ClockConfig` | `LL_RCC_*` 使能/查询 | SystemInit 寄存器序列 | CR/CFGR/PLLCFGR 掩码比对 |
| GPIO | `LL_GPIO_Init` | `LL_GPIO_SetOutputPin`/BSRR | SPL GPIO_Init（MODER/OTYPER/OSPEEDR/PUPDR） | 四寄存器 + AF 比对 |
| EXTI/SYSCFG | `LL_EXTI_*` + `LL_SYSCFG_SetEXTISource` | NVIC | SPL EXTI_Init/EXTI_LineConfig | IMR/EMR/RTSR/FTSR/PR/EXTICR |
| CAN | `HAL_CAN_Init`/`ConfigFilter`/IRQ | `LL_CAN_*` 邮箱/TX/RX | SPL CAN_Init/FilterInit/TX/RX | MCR/BTR/FMR/FM1R/FA1R/邮箱寄存器 |
| ADC | `HAL_ADC_Init` + `HAL_DMA_Init` | `LL_ADC_Start/Stop/Calibrate` | SPL ADC_Init/RegularChannelConfig/CMD | CFGR/SQR/CR/CCR + 校准 |
| DMA | `HAL_DMA_Init`/IRQ | `LL_DMA_EnableStream` | SPL DMA_Init/Cmd/ITConfig | CCR/CNDTR/CPAR/CMAR |
| TIM PWM/时基 | `HAL_TIM_PWM_Init`/`HAL_TIM_Base_Init` | `LL_TIM_SetCompare`/CCR | SPL TIM_OCxInit/TimeBaseInit | PSC/ARR/CCMR/CCER/CCR |
| USART/UART | `HAL_UART_Init` + `HAL_UARTEx_ReceiveToIdle_DMA` | `LL_USART_*` 位级 | SPL USART_Init/ITConfig/DMACmd | BRR/CR1/CR2/CR3 |
| SPI | `HAL_SPI_Init` | `LL_SPI_TransmitReceive8` | SPL SPI_Init/CMD | CR1/CR2/SR |
| FLASH | `HAL_FLASH_Unlock/Erase/Program` | `LL_FLASH_*` 键/锁 | SPL FLASH_Unlock/ErasePage/ProgramWord | KEYR/CR/SR/地址/数据 |
| IWDG/WWDG | `HAL_IWDG_Init/Refresh` | — | SPL IWDG_Init | PR/RLR/SR |
| RNG（PM） | `HAL_RNG_Init`/`Generate` | — | 原厂 RNG 序列 | CR/SR/DR |
| NVIC | CMSIS Core | — | 原厂 NVIC 配置 | ISER/IPR/优先级 |

适配层规则：

1. `rm_hal_*` 不暴露 `HAL_HandleTypeDef`、`LL_*` 或 ST 头文件给业务层。
2. 每个 `rm_hal` API 对应一个“原厂行为契约”（输入、输出、时序、错误码），写入 `docs/HAL_CONTRACTS.md`（Phase 0 生成）。
3. IRQ 回调只调用 `rm_hal` 的事件回调；不在 HAL 回调里跑业务。
4. 每个外设都要有：初始化寄存器轨迹测试、运行时行为测试、错误路径测试。

---

## 4. Vendor 落地规则

```
firmware/vendor/<component>/
├── UPSTREAM.md        # 仓库 URL、tag/commit、取用日期、取用文件范围
├── VERSION            # 版本/commit
├── LICENSE            # 上游许可证原文
├── SHA256SUMS         # 取用文件的哈希
├── patches/           # 默认空；任何补丁都要有理由/上游 issue
└── <上游源码...>
```

- `firmware/vendor.lock`：机器可读锁定表（组件、URL、ref、commit、license、文件哈希）；Phase 0 初始候选见 `docs/vendor.lock.example`。
- `firmware/THIRD_PARTY_NOTICES.md`：MIT/BSD/Apache 归属声明；随固件文档分发。
- **不修改 vendor 源码**。若必须补丁：放 `patches/`，在 `UPSTREAM.md` 记录原因、影响、回归测试；优先向上游提交。
- **若采用 GPL 代码**（RoboRTS/libopencm3 等）：`firmware/LICENSE` 改为 GPL-3.0，保留上游版权声明；GPL 代码集中放 `vendor/gpl/<repo>/`，不得散落到 `common/`；取用 commit/文件写入 `vendor.lock`。这样“能用”和“合规”同时成立。
- **SPL 包**：按家族放 `vendor/stm32-spl/<family>/`；保留 ST 许可证与来源；只取所需外设源文件。
- STM32Cube 只取：
  - `Drivers/STM32F<family>xx_HAL_Driver/`（HAL/LL，BSD-3-Clause）
  - `Drivers/CMSIS/Device/ST/STM32F<family>xx/`（Apache-2.0）
  - 不取 `Middlewares/`、`Projects/`、`Utilities/`（可能含 SLA0044 等不同条款）。
- 配置文件由我们维护：
  - `stm32f0xx_hal_conf.h` / `f3` / `f4`
  - `hal_msp_<mcu>.c`（MSP 回调在 `firmware/src/hal/`，不属于 vendor）
  - `system_stm32f<family>.c` 若需裁剪，放 `platform/` 并记录来源。

---

## 5. 许可证合规

| 许可证 | 处理 |
|---|---|
| MIT / BSD-3 / Apache-2.0 | 可 vendor；保留 LICENSE 与 NOTICE；在 `THIRD_PARTY_NOTICES.md` 声明 |
| GPL-3.0 | **可直接用**；整包以 GPL-3.0 发布，保留上游版权/许可证；GPL 代码集中 `vendor/gpl/` |
| AGPL | 默认不用（网络分发条款不同）；如必须，单独评估 |
| LGPL | 静态链接到固件合规复杂；默认不采用；如必须，单独评估 |
| 原厂专有（DJI 协议/固件） | 以反编译参考为语义源做等价移植/重构；不复制原厂二进制到源码之外 |
| 工具链 GPL + runtime exception | 仅作为编译工具，不进入固件；保留许可证声明 |

强制检查：

- CI 运行 `license_scan.sh`：若 `firmware/` 含 GPL 代码，则必须存在 `LICENSE=GPL-3.0` 且代码位于 `vendor/gpl/`；否则失败。
- 代码评审检查：GPL 代码不得与闭源业务代码混在同一目录；上游版权声明不得删除。
- 若未来要改为非 GPL 发布，必须先移除/替换所有 GPL 代码，并重新做许可证扫描。

---

## 6. 版本锁定与更新流程

1. Phase 0：为每个 V/T 组件选定 tag/commit，下载/解包，计算 SHA256，写入 `vendor.lock`。
2. 记录取用文件清单（只取所需子目录），避免整包引入无关 Middleware。
3. 更新流程：新版本 → diff 取用文件 → 运行全部差分/SIL/HIL → 更新 `vendor.lock` 与 `THIRD_PARTY_NOTICES.md`。
4. 任何 vendor 补丁必须绑定回归用例；无测试的补丁不得合入。
5. 构建必须可离线复现：`tools/fetch_vendor.sh` 从锁定 URL/哈希拉取；CI 使用缓存但校验哈希。

---

## 7. 工作分解：做什么、做到什么程度

| WBS | 工作 | 模式 | 交付 | DoD |
|---|---|---|---|---|
| WP-01 | 供应链锁定与许可证审计 | V/T | `vendor.lock`、`THIRD_PARTY_NOTICES.md`、`UPSTREAM.md` | 所有 V 组件有版本/哈希/许可证；若含 GPL，整包 `LICENSE=GPL-3.0` 且代码在 `vendor/gpl/` |
| WP-02 | CMSIS/启动/链接 | V+A | `platform/stm32f{0,3,4}`、startup、linker、系统时钟 | 三目标可启动到 `main`；向量表/SP 正确 |
| WP-03 | SPL/HAL/LL 适配层 | A | `hal/stm32f{0,3,4}`、`rm_hal_*` 实现、MSP | 优先 SPL 保真；SPL 不支持处用 HAL/LL；每个使用外设有初始化轨迹 + 运行时测试；业务不 include ST 头 |
| WP-04 | OSAL 适配 | A | `osal_rtx.c`、`osal_baremetal.c` | AM/PM 任务表/优先级/栈与报告一致；FI 软定时器/主循环通过 |
| WP-05 | EasyFlash 端口 | V+A | `easyflash_port.c`、env 表、默认值 | 旧数据读取、掉电注入、GC 通过 |
| WP-06 | 协议栈等价移植/重构（以参考为语义源） | R | `common/proto/*`、三 profile、72 命令表 | 三 profile 字节级差分；错误码/池/超时全覆盖 |
| WP-07 | AM 业务域（等价移植/重构） | R | `modules/am/*` | FFT/判定/LED/参数/遥测/命令矩阵 100% |
| WP-08 | FI 业务域（等价移植/重构） | R | `modules/fi/*` | RFID 事务/UID/描述符/命令矩阵 100% |
| WP-09 | PM 业务域（等价移植/重构） | R | `modules/pm/*` | 采样/保护/CAN/EF/Shell/命令矩阵 100% |
| WP-10 | 覆盖与等价性体系 | R/T | `FUNCTION_MAP.tsv`、`HAL_USAGE_MAP.tsv`、`TRACEABILITY.md`、CI | 681/681 函数有归属；72/72 命令有向量；无 orphan |
| WP-11 | 测试与仿真 | T | 单测/差分/SIL/QEMU/Renode/HIL | G1–G6 闸门通过 |
| WP-12 | 文档与发布 | R | 架构/协议/验证/许可证/运维 | 评审通过；可离线构建 |

**不做的事**：

- 不重写 ST SPL/HAL/LL、CMSIS、RTX、EasyFlash；能复用就复用。
- 若采用 RoboRTS/libopencm3 等 GPL 代码，整包以 GPL-3.0 发布，代码集中 `vendor/gpl/`，不混入闭源目录。
- 不复刻原厂 `misc`/`__frame`/绝对地址等逆向结构。
- 不追求二进制逐字节一致；只保证外部契约与行为等价。

---

## 8. 与主架构的衔接

- `ARCHITECTURE.md` §3 L0/L1：`hal/` 是官方 STM32Cube HAL/LL 的适配层；`osal/` 是 RTX/裸机的适配层。
- `ARCHITECTURE.md` §5.5：HAL 接口与本文 §3 选型表一致。
- `ARCHITECTURE.md` §6.2：vendor 列表以本文 §2 为准。
- `MIGRATION_PLAN.md` Phase 0/1：新增供应链锁定、许可证审计、HAL 轨迹测试。
- `TRACEABILITY.md`：定义“功能不遗漏、行为匹配”的清单、指标与证据链。

---

## 9. 参考仓库评估摘要

| 仓库 | 许可证 | 与目标匹配度 | 决策 |
|---|---|---|---|
| `STMicroelectronics/STM32CubeF0/F3/F4` | HAL/LL BSD-3；CMSIS Device Apache-2.0 | 高（官方、三家族齐全） | **V：直接使用 HAL/LL + CMSIS Device** |
| `STMicroelectronics/stm32f0xx/3xx/4xx-hal-driver` | BSD-3-Clause | 高（单组件仓库，便于 pin） | **V：优先单组件仓库** |
| `ARM-software/CMSIS_5` | Apache-2.0 | 高（RTX4/CMSIS Core） | **V：RTX4 保真基线** |
| `ARM-software/CMSIS-RTX` | Apache-2.0 | 高（RTX5） | V（可选，验证后升级） |
| `ARM-software/CMSIS-DSP` | Apache-2.0 | 中（FFT 需差分确认） | V（条件） |
| `armink/EasyFlash` | MIT | 高（PM 原厂同源） | **V：4.0.0** |
| `RoboMaster/RoboRTS-Firmware` | **GPL-3.0-or-later** | 中（F407；通用组件/架构可移植） | **V（条件）：采用则整包 GPL-3.0；DJI 协议不匹配** |
| `libopencm3/libopencm3` | **GPL-3.0 / LGPL-3.0（Phase 0 复核）** | 低（不同 HAL/MCU 支持） | X：不采用 |
| `armink/FlashDB` | Apache-2.0 | 低（会改变 PM 存储格式） | X：未来候选 |
| `FreeRTOS/FreeRTOS-Kernel` | MIT | 中（RTX 备选） | X：备选，不进入当前构建 |
| `ThrowTheSwitch/Unity` | MIT | 高（host 单测） | T：采用 |
| `cmocka/cmocka` | Apache-2.0 | 高（mock/单测） | T：采用 |
| `qemu/qemu` | GPL-2.0 | 中（PM F405 冒烟） | T：工具 |
| `renode/renode` | Apache-2.0（待复核） | 中（F0/F3/F4 平台评估） | T：评估 |
| Zephyr / mbed-os | Apache-2.0 | 低（体量/HAL 不匹配） | 不采用 |
| libopencm3/ChibiOS 等 GPL 系 | GPL/LGPL | 低/许可风险 | 不采用 |

> 结论：**可直接用的“类似嵌入式仓库”主要是标准组件**；业务协议/领域逻辑没有可直接替代的开源实现，必须移植/重构。GPL 仓库可以用，但整包要按 GPL-3.0 发布；硬件不匹配的部分（尤其是 F407→F303/F042）仍需移植与测试。

### 9.1 RoboRTS-Firmware 事实核对

- 平台：STM32F407IGHx（国际开发板 C 型），180 MHz；CAN 电机/IMU，USB 虚拟串口。
- 依赖：STM32Cube FW_F4 V1.24.0、FreeRTOS 10.0.0、CMSIS-RTOS 1.02；MDK-ARM/armcc 或 arm-none-eabi。
- 组件：`application/`、`bsp/`、`components/{algorithm,bmi088,cli,devices,easyflash,event_mgr,log,modules,protocol,referee,soft_timer,support,systemview}`。
- 协议：其 `components/protocol` 是自定义协议（12B 头、10-bit 长度 + 6-bit 版本、不同命令 ID），**不是** AM/FI/PM 的 0x5A + CRC8 0x77 + CRC16 0x1862 + XTEA 协议栈；协议层不能直接复用，只能参考接口/分层。
- 许可证：**GPL-3.0-or-later**（`license.txt`）。
- 结论：可参考/移植 BSP、模块分层、EF/协议/软定时器/事件/日志；**若复制代码，整包改为 GPL-3.0**。其中 EasyFlash 是 MIT 上游，直接取 `armink/EasyFlash` 4.0.0，不取 RoboRTS 副本。
