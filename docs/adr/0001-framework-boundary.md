# ADR-0001：框架供应链边界（复用优先）

- 状态：提议（2026-12-03，按“复用优先/官方 STM32 库”要求修订）
- 关联：`docs/ARCHITECTURE.md` §3/§6、`docs/SUPPLY_CHAIN.md`

## 背景

AM/FI/PM 的原厂镜像由 ARMCC + ST SPL + Keil RTX4 + EasyFlash + DJI Protocol 库构成。本次目标是“完整功能重建”，但“完整”不等于把第三方框架也重写一遍；重写越多，bug 风险越大。因此采用**复用优先**：

- ST SPL 与原厂同源，寄存器序列最接近，作为底层保真首选；
- STM32Cube HAL/LL 是官方现代替代，覆盖 SPL 不足处；
- CMSIS/CMSIS-RTX 是 ARM 标准组件；
- EasyFlash 是 PM 参数持久化的格式与磨损均衡实现，重写会带来兼容风险；
- 真正的产品逻辑是 DJI-LIB（协议栈）与 DJI-APP（板级/业务/命令），没有可直接替代的开源实现，但可以以反编译参考为语义源逐函数等价移植。

## 决策

1. **Vendor（pin 住、不修改源码）**：
   - **官方 STM32 SPL**（F0/F3/F4）：保真优先，直接使用原厂同源外设驱动。
   - 官方 STM32Cube **HAL/LL**（BSD-3-Clause）与 **CMSIS Device**（Apache-2.0）：SPL 不支持或需要现代维护时使用；只取所需子目录。
   - **CMSIS-RTX**（Apache-2.0）：AM/PM 以 CMSIS_5 中的 **RTX4** 为保真基线（与原厂同源）；RTX5 作为后续可选升级。
   - **EasyFlash 4.0.0**（MIT）：与 PM 原厂同版本、同格式。
   - **CMSIS-DSP**（Apache-2.0，可选）：若 `arm_rfft_fast_f32` 与参考 FFT 输出逐值/声明容差一致则直接使用。
2. **适配层**：`hal/` 把 SPL/HAL/LL 封装为 `rm_hal_*`；`osal/` 把 RTX/裸机封装为 `rm_osal_*`。业务层禁止 include ST/CMSIS/RTX 头。
3. **重建**：DJI-LIB（协议/CRC/XTEA/池/分发）、DJI-APP（board/domain/app）、命令 handler、遥测、参数布局逻辑；以反编译参考为语义源，逐函数等价移植/重构，差分验证。
4. **GPL 代码可用**：`RoboMaster/RoboRTS-Firmware`（GPL-3.0-or-later）、`libopencm3`（GPL-3.0）可直接复用；采用即整包以 **GPL-3.0** 发布，代码集中 `vendor/gpl/`。注意 RoboRTS 是 STM32F407 平台，AM/FI/PM 能直接跑的部分有限。
5. **不要求二进制等价**：保留外部内存契约（入口、向量表、参数页、外设地址），内部布局自由。

## 理由

- 复用成熟实现（SPL/RTX/EasyFlash/通用组件）比重写更不容易出 bug；
- SPL 与原厂同源，寄存器序列最接近；HAL/LL 作为 SPL 不足处的现代替代；
- RTX4 与原厂同源，减少调度/时序变量；RTX5 可在验证后升级；
- EasyFlash/RTX 的行为（磨损均衡、掉电恢复、调度）难以短期等价复现；
- 协议/业务没有现成实现，但反编译参考可作为可执行行为源，逐函数移植 + 差分；
- 许可证不是阻碍：若复用 GPL，整包 GPL-3.0 即可。

## 后果

- 需要为每个使用到的外设实现 `rm_hal` 适配层，并以参考反编译的寄存器序列做轨迹/检查点比对；
- SPL/HAL/LL 与原厂行为的差异必须登记到 `DIFFERENCES.md`，并用 HIL 交叉验证；
- 复用跨平台代码（F407→F303/F042）必须逐外设移植与测试，不能假设“能编译就能跑”；
- EasyFlash key/类型/默认值逐项保持，旧参数数据需兼容测试；
- 需要 `vendor.lock`、`UPSTREAM.md`、`THIRD_PARTY_NOTICES.md` 与许可证扫描；
- 若采用 GPL 代码，整包许可证为 GPL-3.0，发布时需提供源码。

## 备选方案

| 方案 | 结论 |
|---|---|
| 直接使用 ST SPL | **采用（保真优先）**；SPL 停更/覆盖不足处用 HAL/LL |
| 直接使用 STM32Cube HAL/LL | 采用（备选/现代维护路径）；需寄存器轨迹验证 |
| 复用 RoboRTS-Firmware | 可用，但整包 GPL-3.0；F407 平台，通用组件可移植，DJI 协议不匹配 |
| 使用 libopencm3 | 不采用：GPL-3.0 且 HAL/API/MCU 覆盖不匹配；如用则整包 GPL-3.0 |
| 重写 SPL/RTX/EasyFlash | 拒绝：成本高、bug 风险大、非项目核心 |
| 使用 CubeMX 生成工程 | 拒绝：生成代码/工程结构不可控，难以做静态内存/分层/差分 |
| 三模块全部裸机、去掉 RTX | 拒绝：AM/PM 的任务/优先级/mailbox 语义需要保留 |
| 保留 ARMCC/Keil 工程 | 拒绝：不可复现、CI 困难；改用 arm-none-eabi-gcc |
