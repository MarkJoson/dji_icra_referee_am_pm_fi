# AM / FI / PM 功能重建 — 分阶段实施计划

状态：设计配套计划（2026-12-03）
上位文档：`docs/ARCHITECTURE.md`
策略：绞杀者模式（Strangler Fig）——参考实现保持可运行，重建实现逐层替换，每阶段有可执行闸门。

---

## 0. 总原则

1. **参考实现不修改**：`project/`（反编译参考构建）与 `organized/` 在重建期间只读；所有修正写进 `reports/` 或在差分用例中记录。
2. **每阶段可回退**：新代码在 `firmware/` 内独立构建；未过闸门不接入生产路径。
3. **先公共后模块**：L1/L2 稳定后再做模块域，避免三份重复返工。
4. **先小后大**：FI（216 函数、裸机、6KB RAM）作为试点；AM 次之；PM 最后。
5. **测试先行**：每个函数先在 `FUNCTION_MAP.tsv` 有归属，再有差分/单测，再写实现。
6. **闸门即合并条件**：G0–G6 未通过不进入下一阶段。

---

## 0.1 2026-12-03 Codex 复核结论

总体：**sound with changes**，五层架构可保留；P0 已修正，P1 在 Phase 0/1 逐项关闭。完整报告见 `docs/reviews/2026-12-03-codex-architecture-review.md`。

| 复核项 | 状态 | 关闭阶段 |
|---|---|---|
| P0 FI 20B 本地 RX 描述符（非线上头） | 已修正文档 | G0 真实 CAN 报文冻结 |
| P0 AM `0xE0` / PM `0x25` 记录长度 | 已修正文档 | G0 布局冻结 |
| P0 AM/FI/PM 应用 Flash 窗口 100/16/128 KiB | 已修正文档 | G0 分区/链接断言 |
| P1 PM 保护截止时间与输出仲裁 | 待设计 | Phase 0 定契约，G3/G6 HIL |
| P1 OSAL 并发/队列/对象寿命语义矩阵 | 待设计 | Phase 0/1 |
| P1 调度、锁上界、时基与 tick 回绕 | 待设计 | Phase 0 |
| P1 静态 RAM/队列/定时器预算 | 待设计 | Phase 0/1 |
| P1 FI 超时、PM 动态命令、A5 CRC 种子 | 待裁决 | Phase 0/G2 |
| P1 掉电恢复与旧格式兼容 | 待设计 | Phase 0/G3 |
| P1 启动/向量/首 IRQ/栈预算 | 待设计 | Phase 0/G1 |
| P1 HAL 状态所有权、DMA/IRQ 语义 | 待设计 | Phase 1 |
| P1 追溯证明力（F-ID 反向检查） | 待设计 | Phase 0 |
| P1 迁移依赖与目标证据 | 待调整 | Phase 0/1 |
| P1 看门狗/故障安全动作 | 待设计 | Phase 0/4 |
| P1 许可证准入矩阵与离线复现 | 待统一 | Phase 0 |

---

## Phase 0 — 行为基线冻结

**目标**：把“参考实现的行为”变成可重复执行的测试资产，而不是文档里的描述。

### 交付物

1. `docs/FUNCTION_MAP.tsv`：1349 行，逐函数映射。
   - 列定义以 `docs/TRACEABILITY.md` §1.2 为准：`addr module old_name classification confidence new_file new_symbol disposition feature_ids test_ids gap_id notes`。
   - 681 个 DJI-APP/DJI-LIB 函数必须为 `reimplement`；653 个 FRAME 为 `vendor`/`platform`/`hal`；15 个 UNKNOWN + 30 条 OPEN 单独裁决。
2. `docs/WIRE_SPEC.md`：三模块 A/B 帧、CRC、XTEA、FI CAN 分片/重组（20B 本地 RX 描述符）、PM 0xA5、地址过滤、池/分发错误码、命令/遥测矩阵；每个长度标“十六进制 + 字节数”。
3. `docs/MEMORY_MAP.md`：三模块 FLASH/RAM/参数页/向量表/栈顶/任务栈；链接脚本约束。
4. `docs/SUPPLY_CHAIN.md` 落地版 + `firmware/vendor.lock` + `THIRD_PARTY_NOTICES.md`：
   - ST SPL（保真优先）、STM32Cube HAL/LL、CMSIS Device、CMSIS-RTX、EasyFlash 的版本/许可证/文件哈希；
   - 若采用 GPL 代码（RoboRTS/libopencm3），整包 `LICENSE=GPL-3.0`，代码集中 `vendor/gpl/`。
5. `docs/HAL_USAGE_MAP.tsv`：每个 `rm_hal_*` → ST HAL/LL API → 原厂证据 → 轨迹/运行时/HIL 测试。
6. `reference/`（或保留 `project/`）：host 参考库 `librm_{am,fi,pm}_ref.a` + 现有 12 项测试；增加统一入口 `ref_<module>_init/reset`；捕获外设寄存器写轨迹。
7. `tests/vectors/`：协议/FFT/RFID/功率/参数页 golden vectors；生成脚本 `tools/wire_gen.py`。
8. `docs/OPEN_ITEMS.md`：30 条 `[OPEN]` 的编号、影响、验证方法、负责人/阶段。
9. 工具链清单：`arm-none-eabi-gcc` 版本、QEMU/Renode 版本、CMake/Ninja；记录安装方式与校验。

### 任务清单

- [ ] 从 `shared/45_FINAL_CLASSIFICATION.tsv` 生成 FUNCTION_MAP 初表，按分析模块分组。
- [ ] 逐模块核对报告中的命令表、遥测周期、错误码、参数布局，写入 WIRE_SPEC/MEMORY_MAP。
- [ ] 锁定 STM32Cube/HAL、CMSIS、RTX、EasyFlash 版本；生成 `vendor.lock` 并做许可证扫描。
- [ ] 建立 HAL_USAGE_MAP：逐外设列出 `rm_hal_*`、ST HAL/LL API、原厂证据与测试。
- [ ] 将现有 `project/tests/unit/*` 归类为参考测试，补 `ref_*_reset` 与内存/寄存器快照接口。
- [ ] 为 CRC/XTEA/帧/池/分发建立三 profile 的标准向量。
- [ ] 为 AM FFT、FI RFID、PM 功率/保护建立输入/期望向量（先覆盖主路径）。
- [ ] 评估 `arm-none-eabi-gcc` 与 QEMU/Renode 可用性；无工具链则记录阻塞项。
- [ ] 评审 30 条 OPEN，决定“先按推断实现 + 容差”还是“等 HIL 补证”。

### 闸门 G0

- `reference` 构建通过，12/12 测试通过。
- FUNCTION_MAP 覆盖 1349 行（1342 functions + 7 manifest-only）；681 个重建目标 100% 有归属。
- WIRE_SPEC/MEMORY_MAP 通过人工评审（与报告地址/常量逐项对照）。
- `vendor.lock`/`THIRD_PARTY_NOTICES.md` 完成；许可证审计通过：若 `firmware/` 含 GPL 代码，则 `firmware/LICENSE=GPL-3.0` 且代码位于 `vendor/gpl/`；否则只允许 MIT/BSD/Apache。
- `HAL_USAGE_MAP.tsv` 与 `docs/HAL_CONTRACTS.md` 初版完成；每个使用外设有轨迹/运行时测试计划。
- 三模块应用 Flash 窗口、持久化记录长度、FI CAN 报文/重组结果冻结；链接脚本分区断言就绪。
- golden vectors 可由脚本重复生成，哈希入库。

---

## Phase 1 — 骨架与 L0/L1

**目标**：建立可编译、可测试、可分层的工程地基。

### 交付物

1. `firmware/CMakeLists.txt` + `cmake/`：host/ARM 双目标、警告、sanitizer、覆盖率。
2. `firmware/tools/fetch_vendor.sh` + `vendor/`：按 `vendor.lock` 拉取 ST SPL（保真优先）、STM32Cube HAL/LL、CMSIS Device、CMSIS-RTX、EasyFlash；生成 `THIRD_PARTY_NOTICES.md`。
3. `config/{common,am,fi,pm}.h` + `wire_profiles.h`：容量、周期、阈值、栈大小、池大小。
4. `platform/{stm32f3,stm32f0,stm32f4}/`：startup、vector、clock、linker 骨架；先不实现全部外设。
5. `hal/{stm32f3,stm32f0,stm32f4}/`：官方 ST SPL（保真优先）/HAL/LL 适配层 + MSP；先实现 GPIO/RCC/FLASH 等基础外设。
6. `common/core/`：`ringbuf`、`mempool`、`event`、`stimer`、`log`、`assert`、`endian`。
7. `common/crypto/`：CRC8/16、XTEA-CBC、SHA-256；三模块共用。
8. `common/hal/` 接口 + `hal/mock/`：内存队列、虚拟时钟、可注入 GPIO/CAN/ADC/SPI/FLASH。
9. `common/osal/` API + host 假后端（pthread 或协作式），为后续 RTX/裸机后端留接口。
10. `tests/hal/`：寄存器轨迹 harness（参考 MMIO 写 vs 适配层写）。
11. `tools/check_layering.py`、`tools/license_scan.sh`：include/符号分层与许可证检查。
12. 单元测试：core/crypto/endian；ASan/UBSan；覆盖率报告。

### 任务清单

- [ ] 在 `firmware/` 建目录与 CMake 骨架；host 先跑通空模块。
- [ ] 按 `vendor.lock` 集成 ST SPL、STM32Cube HAL/LL、CMSIS Device、RTX、EasyFlash；确认只取所需子目录。
- [ ] 定义 `rm_err_t`、基础类型、`RM_STATIC_ASSERT`、`RM_ARRAY_SIZE`。
- [ ] 实现 `endian.h`（`rm_get/put_be16/le16/le32/le_f32`）与单测。
- [ ] 实现 CRC8/16 表驱动与逐位实现，对照报告初值/反射；三模块向量。
- [ ] 实现 XTEA-32-CBC（key/IV、8B 块、零填充、触发位）与单测。
- [ ] 实现 ringbuf（SPSC/MPSC）、mempool（arena + 合并）、event（静态订阅者）、stimer（1ms tick）。
- [ ] 实现 `hal/stm32f3|f0|f4` 的 GPIO/RCC/FLASH 适配与 MSP；优先 SPL，建立寄存器轨迹测试。
- [ ] 实现 mock HAL 的虚拟时钟与队列；支持差分 harness 注入。
- [ ] 接入许可证扫描与 `clang-tidy`/`cppcheck`/`-fanalyzer` 的 CI 脚本（可先 warning-only）。

### 闸门 G1

- host 构建 0 warning（`-Werror`）；ASan/UBSan 全绿。
- common 行覆盖率 ≥ 90%；分层检查 0 violation。
- 所有 crypto/core API 有单测与边界用例（0、最大、超长、未对齐）。

---

## Phase 2 — L2 协议栈

**目标**：一套代码支持三套 wire profile，差分达到字节级一致。

### 交付物

1. `common/proto/frame`：A/B 帧编解码、`0x5A` 容错、12-bit 长度、CRC8/16、XTEA、B→A 转换。
2. `common/proto/transport`：CAN/UART 接口；FI CAN 分片/重组（20B 本地 RX 描述符，非线上头）；PM 0xA5 扩展（独立子模块）。
3. `common/proto/router`：receiver 地址过滤、本机地址、广播。
4. `common/proto/pool`：消息对象、0x2C/0x1C 头、2000ms 超时、0x0F/0x1C 错误。
5. `common/proto/dispatch`：静态命令表、二分查找、0x10/0x17。
6. `common/proto/tx`：优先级发送队列、CAN/UART 刷出。
7. `tests/differential/proto/`：三 profile 帧向量、错误码、池满/超时、地址过滤矩阵。

### 任务清单

- [ ] 定义 `rm_wire_profile_t` 与 `rm_wire_am/fi/pm` 常量；用报告逐字段核对偏移。
- [ ] 实现帧 pack/unpack/CRC/XTEA；对每个命令 ID 生成标准帧。
- [ ] 实现 CAN 传输（经典帧、过滤器、TX/RX 队列）与 FI 8B 分片/按 ID 重组。
- [ ] 实现 UART 传输（DMA/IDLE、流式重组）与 PM A 帧 -1 偏移。
- [ ] 实现 PM 0xA5 扩展帧（CRC8 0xFF/CRC16 0xFFFF）与 CAN1/2 路由。
- [ ] 实现 pool/dispatch/router/tx；错误码路径逐一测试。
- [ ] 差分：与 `reference` 对同一输入比较帧字节、对象头、返回值、错误码。
- [ ] Fuzz：帧解码器与命令长度校验（libFuzzer/AFL）。

### 闸门 G2

- 三 profile 的 A/B 帧字节级一致；CRC/XTEA 向量 100%。
- 池/分发/地址过滤的错误码矩阵 100% 覆盖。
- 差分无未解释差异；模糊测试 24h 无崩溃/越界。

---

## Phase 3A — FI 试点

**目标**：用最小模块验证分层、HAL、OSAL 裸机后端、差分与 SIL 全流程。

### 交付物

1. `modules/fi/board`：时钟、GPIO、SPI1、EXTI、CAN 过滤器、FLASH 描述符页。
2. `modules/fi/domain/rfid`：SPI 寄存器层、芯片初始化、10ms 轮询、读 UID、写块、碰撞/重试、1000ms 重初始化。
3. `modules/fi/domain/uid_queue`：12 槽、去重、add/pop。
4. `modules/fi/domain/led`：PB3/4/5、PA0/1、0x2B、500ms 交替。
5. `modules/fi/domain/descriptor`：`0x08003800`/`0x08003C00`、magic。
6. `modules/fi/app/{cmd_fi,report_fi,scheduler_fi}`：10 条命令、0x1600/0x1500、主循环/软定时器。
7. `tests/differential/fi/*`、`tests/sil/fi/*`、vectors。

### 任务清单

- [ ] 实现 `hal/stm32f0` 的 GPIO/SPI/CAN/FLASH/EXTI/TIM；mock 同接口。
- [ ] 复刻 RFID 命令字节与状态机；芯片型号 `[OPEN]` 用 `rfid_chip_ops` 抽象，先按报告序列实现。
- [ ] 实现 12 槽 UID 队列与去重；边界/满队列测试。
- [ ] 实现描述符/配置页读写、magic、掉电恢复。
- [ ] 实现裸机 OSAL 后端与 20 槽软定时器。
- [ ] SIL 场景：上电、轮询、读卡、写卡、队列上报、心跳、断链。
- [ ] 差分：RFID 事务轨迹、UID 队列、描述符、帧输出。

### 闸门 G3/G4（FI）

- RFID 主路径/碰撞/超时/重试轨迹与参考一致。
- 0x1600/0x1500 周期与字节一致；UID 队列去重/满队列正确。
- RAM ≤ 6KB、Flash ≤ 32KB；栈水位有报告。

---

## Phase 3B — AM

### 交付物

1. `modules/am/board`：时钟、GPIO、CAN 过滤器、ADC/DMA、TIM PWM、FLASH 参数页。
2. `modules/am/domain/adc_fft`：4 路双缓冲、512 点 FFT、32 bin、偏置/缩放。
3. `modules/am/domain/attack_detect`：差分 score、慢速方差、5 拍去抖、事件。
4. `modules/am/domain/led`：5 色、呼吸、CCR、命令。
5. `modules/am/domain/selftest`：boot 完整性、ADC 自采样、HardFault/CAN_SCE、0x1101。
6. `modules/am/domain/params`：双页、magic/UID/CRC、默认表。
7. `modules/am/app/{cmd_am,telemetry_am,tasks_am}`：31 条命令、遥测、RTX 任务表。
8. 差分/SIL/vectors。

### 任务清单

- [ ] 实现 `hal/stm32f3` 的 ADC/DMA/TIM/CAN/FLASH/GPIO。
- [ ] 实现 FFT（与参考同算法/同顺序；差分允许声明 eps）。
- [ ] 实现击打判定阈值/去抖/事件；用参考采样集回归。
- [ ] 实现 LED 效果表与 PWM；用 CCR 写序列差分。
- [ ] 实现参数页读写/默认表/校验；损坏恢复测试。
- [ ] 实现 31 条命令与遥测；边界长度/错误码。
- [ ] RTX 任务表与周期；SIL 场景：上电、采样、击打、LED、断链。

### 闸门 G3/G4（AM）

- FFT/score/去抖与参考在声明容差内一致；LED CCR 序列一致。
- 参数页字节布局/CRC 一致；命令/遥测 100%。
- RAM ≤ 32KB、Flash ≤ 原镜像 + 20%；栈水位报告。

---

## Phase 3C — PM

### 交付物

1. `modules/pm/board`：PLL/时钟、GPIO、ADC1+DMA2、CAN1/2、USART1/6/UART5、EXTI。
2. `modules/pm/domain/power_sample`：9 路扫描、10 点平均、电流多项式、标定。
3. `modules/pm/domain/protection`：阈值/积分/回滞、过流锁存、短路 EXTI、2500ms 看门狗。
4. `modules/pm/domain/power_output`：PB0/1/2、bit10、0xFF、日志。
5. `modules/pm/domain/can_motor`：发送队列、RX 路由、0x1809、0x1801。
6. `modules/pm/domain/easyflash_params`：EF 初始化、env 读写、power_auto/cheakin_info/factory_fg。
7. `modules/pm/domain/shell`：USART6、调试函数、SHA-256/RNG 密码。
8. `modules/pm/domain/autotest`：通信自检/回环。
9. `modules/pm/app/{cmd_pm,tasks_pm}`：31 条命令、9 任务表。
10. 差分/SIL/vectors；EF 掉电注入。

### 任务清单

- [ ] 实现 `hal/stm32f4` 的 ADC/DMA/CAN/USART/EXTI/FLASH/GPIO/RNG。
- [ ] 复刻功率换算（scale/bias、三次多项式、10 点平均）；逐通道差分。
- [ ] 复刻过流积分/回滞/锁存/短路/看门狗；故障注入。
- [ ] 实现 CAN 电机路由/透传/反馈注入；总线错误路径。
- [ ] 接入 pin 的 EasyFlash；保留 key/类型/默认值；掉电注入。
- [ ] 实现 Shell/调试函数/密码；边界与权限。
- [ ] 实现 31 条命令、0xA5 扩展、0x1803/0x1805/0x1807/0x2F。
- [ ] RTX 任务表/优先级/栈；SIL 场景：上电、采样、保护、CAN、EF、Shell。

### 闸门 G3/G4（PM）

- 9 路转换/积分/保护动作与参考一致（浮点容差声明）。
- CAN 路由/透传/反馈字节一致；EF 读写与旧数据兼容。
- 31 条命令/0xA5/遥测 100%；RAM ≤ 128 KiB、Flash ≤ 128 KiB（`0x08020000–0x08040000`）；栈水位报告。

---

## Phase 4 — 集成、ARM 与冒烟

### 交付物

1. OSAL RTX 后端（AM/PM）与裸机后端（FI）最终版；任务/工作项表。
2. 看门狗、故障处理、日志、版本/身份。
3. 三目标 ARM 构建：`rm_am.elf`、`rm_fi.elf`、`rm_pm.elf` + `.map`/`.bin`。
4. QEMU/Renode smoke：启动、向量表、RTOS、WDT、无 HardFault。
5. `tools/size_report.py`、`tools/stack_report.py`；CI 汇总。
6. 完整 SIL 回归（三模块全场景）。

### 任务清单

- [ ] RTX4（CMSIS_5）适配为保真基线；任务优先级/栈/周期按报告；RTX5 仅作验证后升级。
- [ ] 裸机主循环/软定时器/ISR 队列最终化。
- [ ] 看门狗任务与心跳矩阵；故障注入。
- [ ] ARM 构建脚本 + 链接脚本 + size 预算。
- [ ] QEMU `netduinoplus2`（PM）smoke；AM/FI 评估 Renode 或 host SIL。
- [ ] 长跑 SIL（≥24h 虚拟时间）与内存/队列水位。

### 闸门 G5

- 三目标 ARM 构建 0 warning；size 在预算内；QEMU/Renode smoke 通过。
- 栈水位/队列水位有报告且留 ≥20% 余量。
- SIL 全场景通过；无泄漏/越界/竞态（host TSan）。

---

## Phase 5 — HIL 验收与切换

### 交付物

1. HIL 台架用例：CAN 分析仪、USART、ADC 注入、RFID 卡、可编程电源、短路/过流注入。
2. 验收报告：功能、时序、故障、长跑、兼容性（旧参数/旧命令）。
3. 生产构建与发布说明；`reference` 退役为测试 oracle（保留在仓库/CI）。
4. 文档：架构、协议、验证、运维、已知限制。

### 闸门 G6

- HIL 用例 100% 通过；长跑 ≥24h 无故障。
- 旧参数页/EF 数据可读写；升级/回滚路径验证。
- 代码评审/静态分析/覆盖率/尺寸全部达标。

---

## 并行与依赖

```
Phase 0 ──► Phase 1 ──► Phase 2 ──┬─► Phase 3A (FI) ──┐
                                  ├─► Phase 3B (AM) ──┼─► Phase 4 ──► Phase 5
                                  └─► Phase 3C (PM) ──┘
```

- Phase 1 的 core/crypto 与 Phase 2 的 frame/crypto 可并行，但 frame 依赖 core/endian。
- Phase 3A/3B/3C 可在 Phase 2 稳定后并行；共享 HAL 接口先冻结。
- 每阶段结束更新 `docs/ARCHITECTURE.md` 的“现状”与 `FUNCTION_MAP.tsv` 状态列。

## 当前下一步（建议）

1. 执行 Phase 0：生成 `FUNCTION_MAP.tsv` 初表与 `WIRE_SPEC.md`，把 30 条 OPEN 建表。
2. 安装/确认 `arm-none-eabi-gcc`（Phase 1 需要）；若无法安装，先完成 host 侧。
3. 搭 `firmware/` 骨架与 `common/core`、`common/crypto`，跑通第一批单测。
