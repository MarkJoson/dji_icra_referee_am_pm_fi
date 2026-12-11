# 功能覆盖与行为等价性保证

状态：设计配套方法（2026-12-03）
上位文档：`docs/ARCHITECTURE.md`
关联：`docs/SUPPLY_CHAIN.md`、`docs/MIGRATION_PLAN.md`

目标：**没有无归属的函数，没有未测试的命令，没有未记录的差异。**
方法：三层清单 + 七类证据（E1–E7）+ 强制闸门 + 差异裁决闭环。

---

## 0. 核心指标（验收口径）

| 指标 | 目标 | 证据 |
|---|---:|---|
| 函数归属 | 1349/1349 行（681 重建 + 653 FRAME + 15 UNKNOWN） | `FUNCTION_MAP.tsv` |
| 重建函数覆盖 | 681/681 有实现与测试/差分 | `FUNCTION_MAP.tsv` + CI |
| 命令覆盖 | 72/72（AM 31 + FI 10 + PM 31）× A/B 帧 × 三 profile | `COMMAND_MATRIX.tsv` + 向量 |
| 遥测覆盖 | 100% ID、周期、触发条件 | `TELEMETRY_MATRIX.tsv` + SIL |
| 错误码覆盖 | 100% 已记录错误码/失败路径 | 错误注入用例 |
| 外设覆盖 | 100% 使用到的外设/IRQ | `HAL_USAGE_MAP.tsv` + 寄存器轨迹 |
| 任务/周期覆盖 | 100% 任务/工作项/周期 | 任务表 + SIL/HIL |
| 持久化覆盖 | 100% 字段/key/魔数/CRC | 布局向量 + 掉电注入 |
| 代码覆盖率 | common ≥90%，proto ≥95% 分支，domain ≥80% | gcov/llvm-cov |
| 差异记录 | 所有允许差异有 ID、理由、审批 | `DIFFERENCES.md` |
| OPEN 项 | 全部有 owner/阶段/验证方法 | `OPEN_ITEMS.md` |

---

## 1. 三层清单

### 1.1 功能清单（F-IDs）

从报告/命令表/任务表/外设表提取，按模块与领域编号：

```
F-AM-BOOT-001      上电/时钟/CAN/ADC/DMA 初始化
F-AM-ATTACK-001    4 路 ADC 采样与 512 点 FFT
F-AM-ATTACK-002    通道差分 score≥5 判定
F-AM-ATTACK-003    5 拍去抖与 0x150/0x151 事件
F-AM-LED-001       5 色表与呼吸效果
...
F-FI-RFID-001      SPI 初始化与芯片复位/寄存器序列
F-FI-RFID-002      10ms 轮询读 UID
F-FI-RFID-003      写块/CRC16/回读校验/重试
F-FI-UID-001       12 槽队列与去重
...
F-PM-POWER-001     9 路 ADC 扫描与 DMA
F-PM-POWER-002     电压 10 点平均/电流多项式修正
F-PM-PROT-001      过流积分/回滞/锁存
F-PM-PROT-002      短路 EXTI 与三路输出
...
```

每个 F-ID 必须包含：描述、输入/输出、时序、错误路径、来源证据（报告 §/地址）、实现文件、测试 ID。

### 1.2 函数清单（FUNCTION_MAP.tsv）

以 `shared/45_FINAL_CLASSIFICATION.tsv` 为源，一行一个反编译函数：

```
addr  module  old_name  classification  confidence  new_file  new_symbol
disposition  feature_ids  test_ids  gap_id  notes
```

`disposition`：

| 值 | 含义 | 要求 |
|---|---|---|
| `reimplement` | 以参考为语义源的等价移植/重构（不是凭空重写） | 必须有实现文件 + 至少一条测试/差分 |
| `vendor` | 由 ST SPL/HAL/LL/CMSIS/RTX/EF 提供 | 映射到 vendor 组件 + 使用点 |
| `hardware-only` | 仅寄存器/中断入口 | HAL/IRQ 映射 + 轨迹测试 |
| `drop-dead` | 确认死代码/无引用 | 证据 + 评审 |
| `open` | 尚未裁决 | gap_id + owner + 阶段 |

规则：

- 681 个 DJI-APP/DJI-LIB 必须为 `reimplement`；653 个 FRAME 必须为 `vendor`/`hardware-only`；15 个 UNKNOWN 必须在 Phase 0 裁决。
- 任何 `reimplement` 不得没有 `feature_ids` 或 `test_ids`；允许“测试待补”但必须挂 gap。
- 任何 `vendor` 必须能定位到 `vendor.lock` 的组件与文件。

### 1.3 HAL 使用清单（HAL_USAGE_MAP.tsv）

一行一个使用到的 ST HAL/LL API 或外设：

```
id  module  peripheral  rm_hal_api  st_driver  st_api  original_evidence
register_contract  trace_test  runtime_test  hiltest  status
```

示例：

```
H-AM-ADC-001  AM  ADC1/DMA1  rm_hal_adc_start_dma  stm32f3xx_ll_adc  LL_ADC_StartConversion
  AM 0x0800BB34/08006BF0  docs/HAL_CONTRACTS.md#adc  tests/hal/am_adc_trace  ...
```

规则：

- 每个 `rm_hal_*` API 至少映射一个 ST HAL/LL 调用或寄存器序列。
- 每个外设初始化都有寄存器轨迹测试；每个运行时路径有 SIL/HIL 用例。
- 未使用的 HAL/LL 文件不 vendor；减少供应链面。

---

## 2. 证据类型与等价性方法

| 代号 | 证据 | 适用 | 判定 |
|---|---|---|---|
| **E1** | 协议字节向量 | 帧/CRC/XTEA/池/分发 | 逐字节相等 |
| **E2** | 函数/状态机差分 | 纯函数、FSM、协议 handler | 返回值/输出/状态逐值；浮点声明 eps |
| **E3** | 寄存器轨迹 | HAL/LL 适配、板级初始化 | 轨迹/检查点语义等价（见 §3） |
| **E4** | SIL 场景 | 整机行为、命令/遥测、故障 | 输出帧/周期/状态一致 |
| **E5** | QEMU/Renode smoke | 启动/调度/WDT | 无 fault、任务周期正确 |
| **E6** | HIL | 硬件时序/模拟量/保护 | 示波器/分析仪/电源测量在容差内 |
| **E7** | 静态与覆盖率 | 全代码 | 0 告警、覆盖率/分层/尺寸闸门 |

> 复用优先：vendor 代码（SPL/HAL/LL/RTX/EF）本身不重测其内部实现，但其**集成点**必须有测试；从外部仓库移植的代码按 `reimplement` 同等要求做差分/HIL。

### 2.1 协议（E1）

- 每个命令 ID × A/B 帧 × 三 profile 生成标准向量：正常、最小、最大、超长、CRC 错、XTEA 错、池空、无 handler、无对象。
- 期望值来自参考实现（反编译构建）与报告常量；向量入库并带生成脚本。
- 任何帧字节差异视为失败，不允许“差不多”。

### 2.2 函数/状态机（E2）

- 纯函数：相同输入 → 返回值/输出缓冲逐值比较；浮点默认位相等，FFT/功率允许声明 eps。
- 状态机：建立相同初始内存/上下文，按事件序列逐步执行，比较每步状态、输出、计时器、队列。
- handler：输入帧 → 输出帧/事件/状态；覆盖长度/CRC/加密/地址过滤分支。

### 2.3 寄存器轨迹（E3）

参考实现（反编译）在 host 上写 shadow MMIO；新适配层写同一寄存器模型。比较：

1. **初始化序列**：最终寄存器值按掩码比较；允许的额外位/顺序差异必须在 `DIFFERENCES.md` 登记。
2. **热路径**：关键写（CAN 邮箱、ADC CR、DMA CCR、TIM CCR、FLASH KEYR/CR、USART DR/CR）逐次比较。
3. **时序**：寄存器写之间的虚拟时间/中断点；HIL 用逻辑分析仪测量。
4. **错误路径**：总线错误、溢出、FLASH 失败、CAN 错误。

语义等价规则：

- 只比较有定义的位；保留位/未实现位不比较。
- 写顺序不同但最终状态与可观察行为一致 → 允许，但需登记。
- 中断使能/清除顺序影响可观察行为 → 不允许，必须一致。
- HAL 额外状态机延时（如超时轮询）必须证明不影响时序契约。

执行环境：

- LL/轻量路径可在 host 上编译，写 fake MMIO，适合快速回归。
- 完整 HAL 的寄存器轨迹在 QEMU/Renode/HIL 采集；host 侧记录适配层意图与调用序列，目标侧记录真实寄存器写，二者用同一 trace schema 对齐。
- 无法在 host 复现的时序（CAN 位时序、ADC 校准、RFID SPI、FLASH 编程）以 HIL 为准，host 只做逻辑/顺序检查。

### 2.4 SIL 场景（E4）

- 虚拟时钟 + Mock HAL：注入 CAN/UART 帧、ADC 采样、SPI 响应、GPIO/EXTI、FLASH 内容。
- 场景：上电、命令风暴、遥测周期、断链/看门狗、参数损坏、错误注入、长跑。
- 比较：输出帧序列、周期、内部状态快照、队列水位、错误计数。
- 参考侧同样跑 SIL（反编译构建 + shadow MMIO），逐场景比对。

### 2.5 时序等价

- 任务周期/优先级：按报告任务表配置；SIL 虚拟 tick 与 HIL 实测双重验证。
- 关键时序：ADC 半满/全满、CAN 收发、UART 921600、RFID 10ms 轮询/50ms 重试/1000ms 重初始化、PM 2500ms 看门狗、500ms 遥测。
- 容差：按报告/硬件规格定义（如 ±1 tick、±1 UART 位、±5% 模拟量），并在测试用例中显式声明。

### 2.6 持久化等价

- 布局：字段偏移、宽度、endian、magic、CRC、版本；逐字节向量。
- 行为：写入/擦除/回读/损坏恢复/掉电注入（在写页/写 EF 过程中断电）。
- 兼容：用旧固件生成的参数/EF 数据启动新固件；用新固件写的数据回读旧格式校验。

### 2.7 故障路径

- 注入：CRC 错、长度越界、池满、队列满、看门狗、FLASH 失败、CAN 总线错误、ADC 溢出、短路/过流、RFID 超时/碰撞。
- 期望：错误码、日志、状态、恢复/复位行为与参考一致。

---

## 3. 差分测试架构

```
┌──────────────┐     same input vectors      ┌──────────────────┐
│ Reference    │ ──────────────────────────► │ New firmware     │
│ (decompiled) │                             │ (firmware/)      │
│ shadow MMIO  │                             │ mock/real HAL    │
└──────┬───────┘                             └────────┬─────────┘
       │ snapshot: return/buffers/SRAM/MMIO/events    │
       └──────────────────┬───────────────────────────┘
                          ▼
                  compare + triage
                  ├─ new bug → fix
                  ├─ reference bug → report/ADR
                  └─ allowed diff → DIFFERENCES.md
```

要求：

- 每个 `reimplement` 函数至少一条差分用例；无法差分的（硬件专用）必须挂 `hardware-only` + HIL 用例。
- 差分用例声明覆盖的 `FUNCTION_MAP` 行与 `F-IDs`。
- 失败先分类：新实现错 / 参考错 / 允许差异；不允许“跳过”。
- 长跑/随机化：帧 fuzz、状态机随机事件、参数随机损坏。

---

## 4. 覆盖率与闸门

| Gate | 覆盖要求 |
|---|---|
| G0 | FUNCTION_MAP 100%；COMMAND/TELEMETRY/HAL_USAGE 清单初版；golden vectors 可重复生成 |
| G1 | common 单测 ≥90%；分层检查 0 violation；vendor.lock/许可证审计完成 |
| G2 | 72/72 命令 × A/B × 三 profile；错误码 100%；池/超时/地址过滤矩阵 100% |
| G3 | 各模块域功能矩阵 100%；FFT/RFID/功率差分通过；浮点 eps 登记 |
| G4 | SIL 全场景 100%；时序/周期/状态一致；无泄漏/越界/竞态 |
| G5 | ARM 构建 0 warning；size 预算；QEMU/Renode smoke；栈水位 ≥20% 余量 |
| G6 | HIL 用例 100%；长跑 ≥24h；旧参数/EF 兼容；故障注入通过 |

覆盖率工具：

- `tools/coverage_matrix.py`：读 FUNCTION_MAP/COMMAND_MATRIX/TELEMETRY_MATRIX，输出未覆盖清单。
- `tools/hal_usage_map.py`：扫描 `rm_hal_*` 调用与 vendor 使用，生成 HAL_USAGE_MAP。
- `tools/trace_diff.py`：比较参考/新实现的 MMIO/SRAM/事件轨迹。
- `tools/gap_report.py`：聚合 OPEN/DIFFERENCES/未覆盖项。
- CI：每次 PR 生成覆盖率/差异报告；G 闸门失败即阻断。

### 4.1 2026-12-03 复核补强

- 增加反向追溯：`requirement_id → variant/state → stimulus → observable → acceptance → result`；FUNCTION_MAP 只是索引，不能替代需求级验证。
- 覆盖率分母按“适用组合”计算：命令 × 合法状态 × 方向 × profile；明确“应拒绝/不适用”，避免把无效组合计入分母。
- G2 只验 codec/帧/CRC/池；handler 副作用、状态迁移在 G3/G4 验，不能用一个早于业务交付的闸门代替。
- 关键行为保留独立实测样本（真实 CAN/UART 报文、旧参数镜像、物理波形），避免 golden/mock/覆盖分母共享同一个错误。
- 状态比较使用规范化快照，不直接比裸 SRAM；无法采集的内部写用可观测引脚/总线结果替代。

---

## 5. 差异与 OPEN 管理

### 5.1 DIFFERENCES.md

每个允许差异一行：

```
id  module  area  reference_behavior  new_behavior  reason  evidence  approver  expiry
```

示例：HAL 初始化多写一个保留位、FFT 浮点 1 ULP、任务启动顺序不同但可观察行为一致。**没有记录的差异视为 bug。**

### 5.2 OPEN_ITEMS.md

30 条 `[OPEN]` + 新发现项：

```
id  module  description  impact  evidence  owner  phase  resolution  status
```

规则：

- 任何 `[OPEN]` 不得阻塞 Phase 0 的清单化；但必须在对应 Phase 前关闭或转为“已登记差异 + 容差”。
- 无法补证的项（如 RFID 芯片型号）用适配器隔离，HIL 测量后回填。
- 每条 OPEN 必须绑定至少一个测试/测量方法。

---

## 6. 评审清单（合并前必查）

- [ ] 新增/修改的每个函数在 FUNCTION_MAP 中有行，且 `disposition` 正确。
- [ ] 每个命令/遥测/错误码有向量或场景。
- [ ] 每个 `rm_hal_*` 使用有 HAL_USAGE_MAP 行与测试。
- [ ] 没有直接 include ST HAL/LL/CMSIS 头（业务层）。
- [ ] 没有从 GPL 仓库复制的代码/注释/常量表。
- [ ] 差分失败已分类，允许差异已登记。
- [ ] 新增 vendor 文件有 UPSTREAM/VERSION/LICENSE/SHA256。
- [ ] 覆盖率/尺寸/栈水位达标。
- [ ] 文档（ARCHITECTURE/SUPPLY_CHAIN/TRACEABILITY）同步更新。

---

## 7. 初始已知缺口（Phase 0 首轮）

| 类别 | 项 | 处理 |
|---|---|---|
| AM | scatter 第二源 `0x08012AB0` 之后不可见 | 参考构建行为 + HIL/链接脚本约束；登记 OPEN |
| AM | 描述符 `prio=0xFFFE` 语义、`0x0800A8B0` 无调用者 | 差分/死代码裁决 |
| AM | CAN 位时序（APB1 分频） | HIL/CAN 分析仪测量；配置表 |
| FI | RFID 芯片型号/UID 表容量 | `rfid_chip_ops` 抽象；HIL 读卡测量 |
| FI | `0x100–0x11F` 目的地址落未初始化寄存器 | 防御性校验 + 差分 |
| PM | CAN 扩展 CRC16 种子来自 RAM `0x200006DE` | 参考构建追踪 + HIL |
| PM | FACTORY_INST 参数未显式传入 | 差分/EF 回读 |
| PM | RTX 符号名无字节级 ABI 反证 | RTX4 同源 + 调度轨迹 |
| HAL | ST HAL/LL 与 SPL 初始化差异 | 寄存器轨迹 + 语义等价规则 + HIL |
| 参考 oracle | 64 位 host 上参考 XTEA-CBC 部分块路径不可用：decompiled 函数把栈地址经 32 位 `int` 传递，会截断；log/CRC/block 已差分通过 | CBC 用 32 位构建或 HIL 验证；host 只验 block/CRC/满块逻辑 |
| 协议 | 三 profile 偏移/长度边界 | 字节向量 + fuzz |
| 测试 | 参考验证 partial | 关键路径 HIL 交叉验证 |

> 这张表在 Phase 0 扩展为 `OPEN_ITEMS.md`，并与 `DIFFERENCES.md` 双向链接。
