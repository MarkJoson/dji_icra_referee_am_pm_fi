# AM / FI / PM 固件功能重建 — 工业级架构设计

状态：设计草案（2026-12-03）
范围：AM 6.0.0.4（am_v6 系列）、FI 6.0.0.7、PM 7.0.0.2 三个模块的完整功能重建
输入：`reports/{AM,FI,PM}_report.md`、`reports/{AM,FI,PM}_verification.md`、`reports/FINAL_report.md`、`shared/45_FINAL_CLASSIFICATION.tsv`、`organized/<fw>/`、`project/` 参考工程
参考范本：`rebuild_mc02` 的 L0–L4 分层、上下文注入、表驱动分发与分阶段绞杀式迁移

---

## 0. 结论摘要

1. **重建目标不是“把反编译代码整理得能编译”，而是源码级重写**：外部行为、线上协议、持久化格式、外设时序保持等价；内部彻底摆脱绝对地址、`__frame` 宏、Ghidra 类型和寄存器直写。
2. **新建 `firmware/` 统一工程**，三模块共用一套 `common/`（协议栈、crypto、core、OSAL/HAL 接口），各模块只保留 board、domain、app 与配置。现有 `project/` 降级为**参考预言机（reference oracle）**，用于差分测试，不再作为生产构建。
3. **五层单向依赖**：`L0 platform/hal/osal` → `L1 core/crypto` → `L2 proto` → `L3 domain` → `L4 app`。公共层不知道任何具体模块；模块之间禁止互相包含。
4. **复用优先、框架按供应链边界处理**：CMSIS、官方 STM32 库（**SPL 保真优先**，HAL/LL 备选）、CMSIS-RTX、EasyFlash 作为 pin 住的 vendor 依赖；业务只依赖 `rm_hal`/`rm_osal` 适配层。能直接用成熟实现就不自己写；若复用 GPL 代码，整包按 GPL-3.0 发布。重建对象是 DJI-LIB + DJI-APP + 板级逻辑。供应链清单见 `docs/SUPPLY_CHAIN.md`。
5. **协议栈一套代码、三套 wire profile**：A/B 帧、CAN/UART 传输、FI 的 CAN 分片/重组（20B 为本地 RX 描述符，不是线上头）、PM 的 A 帧整体 -1 与 0xA5 扩展帧，全部由 profile/transport 参数化，不做三份复制。
6. **OSAL 双后端**：AM/PM 使用 RTX（RTX4 保真基线；RTX5 可选），FI 使用裸机主循环 + 软定时器；业务/应用代码只依赖 `rm_osal` API。
7. **静态内存**：初始化后零动态分配；协议池、事件队列、任务栈、UID 队列全部静态配置，配套内存预算与栈水位闸门。
8. **验证以差分测试为主**：以现有反编译参考构建为 oracle，纯函数逐值比对、状态机逐拍比对、整机 SIL 场景回放；QEMU/Renode 只做启动与调度冒烟；HIL 作为最终验收。
9. **实施顺序**：Phase 0 冻结行为基线 → Phase 1 L0/L1 → Phase 2 L2 协议栈 → Phase 3 先 FI（最小、裸机）再 AM、PM → Phase 4 任务集成 → Phase 5 验收切换。

---

## 1. 现状诊断

### 1.1 当前工作区实际状态

| 目录 | 实际角色 | 问题 |
|---|---|---|
| `analysis/`、`reports/`、`shared/` | 逆向结论与逐函数分类 | 结论完整，但验证均为 `partial`，仍有 30 条 `[OPEN]` |
| `organized/<fw>/app/*.c` | 按业务粗分组的 Ghidra 反编译代码 | 绝对地址、`undefined*` 类型、全局宏别名、寄存器直写、无错误处理 |
| `organized/<fw>/_decompiled/*.c` | 逐函数反编译单元 | 同上，且函数边界/参数存在已记录的导出补丁 |
| `project/` | 把 `organized/` 编译到主机的参考工程 | 使用 shadow MMIO + 固定地址 mmap；当前 12/12 测试通过；无 ARM 构建、无分层、无完整差分框架 |
| `exports/`、`exports_renamed/` | Ghidra 导出 | 只读证据，不作为源码 |
| `docs/` | 空 | 本次设计落在这里 |

### 1.2 为什么不能“直接修补”反编译代码

- **地址绑定**：`project/platform/<fw>/*_shadow.c` 把镜像、RAM、外设寄存器映射到固定地址；业务逻辑依赖 `0x2000xxxx`、`0x4000xxxx` 等绝对地址，无法换 MCU/换链接布局。
- **类型与边界缺失**：`undefined4`、`__frame + offset`、`param_1..param_10` 没有类型约束，任何重构都可能静默改变语义。
- **业务与寄存器混杂**：ADC/CAN/FLASH 寄存器序列直接出现在业务函数中，无法在 host 上单测，也无法替换为 mock。
- **构建不可持续**：`organized` 文件是逆向产物，不是可维护源码；新增测试/修复只能围绕反编译结构打补丁。
- **未决问题被掩盖**：30 条 `[OPEN]`（AM scatter 源、CAN 位时序、FI RFID 芯片型号、PM CAN 扩展 CRC 种子等）需要在架构中显式建模和隔离，而不是继续埋在反编译里。

### 1.3 可复用的资产

- 完整函数清单与分类：补丁后 `functions.tsv` 为 AM 441 / FI 216 / PM 685（合计 1342）；合并 manifest-only 的 `shared/45_FINAL_CLASSIFICATION.tsv` 共 1349 行。DJI-APP 412 + DJI-LIB 269 = 681 个，是重建主体。
- 行为结论：帧格式、CRC/XTEA、命令表、任务拓扑、内存布局、阈值与周期，均已写入报告并有地址级证据。
- 参考构建：`project/` 已能把反编译代码在 host 上跑起来，12 项测试可作为差分 oracle 的起点。
- 补丁后的导出与边界修正：`reports/EXPORT_PATCH_2026-12-02.md` 记录了函数补建、边界修正与分类修订，重建时必须以补丁后结论为准。

---

## 2. 设计目标与外部契约

### 2.1 设计目标

1. **功能等价**：所有对外可见行为与参考实现一致，包括帧字节、命令响应、遥测周期、参数布局、外设时序、故障路径。
2. **工业级可维护性**：分层、单一职责、显式依赖、静态内存、错误返回、可单测、可静态分析。
3. **三模块共用一套框架**：公共协议栈与核心库只写一次；模块差异通过配置与 profile 表达。
4. **可移植**：同一套业务代码可编译到 host（Mock HAL）与三颗真实 MCU（ARM GCC）。
5. **可验证**：每个重建函数都能映射到反编译参考与至少一条测试/差分路径。
6. **不追求二进制等价**：不要求指令级/布局级一致；但必须保留 bootloader 入口、向量表基址、参数页地址等外部内存契约。

### 2.2 外部契约（必须冻结）

| 契约 | AM | FI | PM |
|---|---|---|---|
| App 基址 / 向量表 | `0x08005000` | `0x08004000` | `0x08020000` |
| 应用 Flash 窗口 | `0x08005000–0x0801E000`（100 KiB） | `0x08004000–0x08008000`（16 KiB） | `0x08020000–0x08040000`（128 KiB） |
| 初始 SP | `0x20007FE0` | `0x20001800` | `0x200168E8` |
| 参数/持久化 | 出厂页 `0x0801E000`、用户页 `0x0801F800`（`0xE0` 字节 = 224 B、magic/UID/CRC） | 描述符页 `0x08003800`、配置块 `0x08003C00`（`0x28` 字节 = 40 B、magic `0x5DFF09E4`） | EasyFlash `0x08040000–0x080A0000` |
| 传输 | CAN1 经典帧 | CAN1 经典帧；协议字节按 8B/帧分片，接收侧组装为 20B 本地 RX 描述符（非线上头） | USART1 `921600 8N1` + DMA2；另 CAN1/CAN2 电机、USART6 Shell、UART5 Reserve |
| 协议 | DJI A/B 帧、CRC8/16、XTEA-CBC、31 条命令 | 同左（裁剪 FIFO，无断言）、10 条命令 | 同左（A 帧整体 -1）、31 条命令、0xA5 CAN 扩展帧、哈希分发 |
| 执行模型 | Keil RTX，4 类任务 | 裸机，10/100/500ms 主循环 + 1ms 软定时器 | Keil RTX，START + 8 任务 |
| 关键业务 | 4 路 ADC→FFT→击打判定、灯效、自检 | SPI RFID 事务、12 槽 UID 队列、灯效、描述符持久化 | 9 路 ADC→电源保护、过流积分、短路锁存、CAN 电机、EasyFlash、Shell |
| 启动约定 | bootloader 在 `0x08000000–0x08004FFF` | bootloader 在 `0x08000000–0x08003FFF` | bootloader 在 `0x08000000–0x0801FFFF` |
| 版本/身份 | 模块类型 2（Armor） | RFID 前端（模块索引 14） | 模块类型 15（powerboard），内部版本 `6.1.0.10` |

> 所有地址与常量以 `reports/` 的 `[CONFIRMED]` 结论为准；`[OPEN]` 项在 §10 建表跟踪，不在代码中硬编码猜测值。

### 2.3 非目标

- 不要求与原厂二进制逐字节一致、不要求函数地址/段布局一致。
- 不重建 CMSIS/STM32Cube HAL/LL/RTX/EasyFlash 的内部实现；只保证通过 `rm_hal`/`rm_osal` 适配层使用它们。
- 不复刻原厂的架构缺陷（无锁链表复用、1ms 空转轮询、巨型 `misc` 文件）。
- 不在本阶段实现 OTA/升级打包链；AM/FI/PM 的 bootloader 不在镜像内，保持既有交接契约。

---

## 3. 总体架构

### 3.1 五层单向依赖

```
┌─────────────────────────────────────────────────────────────────────┐
│ L4 app/        组合根、任务/主循环、命令 handler、遥测、看门狗、生命周期 │
│                am_app / fi_app / pm_app                              │
├─────────────────────────────────────────────────────────────────────┤
│ L3 domain/     共享：params/identity；模块域：                        │
│                AM attack_detect / led / selftest                     │
│                FI rfid / uid_queue / led / descriptor                │
│                PM power_sample / protection / power_output /          │
│                   can_motor / easyflash_params / shell / autotest     │
├─────────────────────────────────────────────────────────────────────┤
│ L2 proto/      frame codec（A/B profile）、transport（CAN/UART）、     │
│                router/address filter、msg pool、dispatch、tx queue    │
├─────────────────────────────────────────────────────────────────────┤
│ L1 core/       ringbuf、mempool、event bus、stimer、log、assert、      │
│    crypto/     endian、CRC8/16、XTEA-CBC、SHA-256（PM Shell）          │
├─────────────────────────────────────────────────────────────────────┤
│ L0 platform/   startup、vector、clock、linker、CMSIS device           │
│    hal/        rm_hal 适配层（官方 STM32Cube HAL/LL + mock）          │
│    osal/       RTX 适配（AM/PM）、裸机后端（FI）、临界区、tick         │
│    vendor/     STM32Cube HAL/LL、CMSIS、RTX、EasyFlash（pin 住）      │
└─────────────────────────────────────────────────────────────────────┘
```

依赖规则：

1. 只允许上层依赖下层；下层不得包含上层头文件。
2. `common/`（L1/L2）不知道任何 `am_`/`fi_`/`pm_` 符号；模块差异只能通过 `config/<module>.h` 与 `wire_profile` 传入。
3. `domain/` 不得访问寄存器或 CMSIS；只能调用 `hal_*`/`core_*`/`proto_*`/`osal_*`。
4. `hal/` 不得调用 `domain/`/`app/`；中断回调只投递事件或写环形队列。`hal/` 内部可依赖 vendor 的 ST HAL/LL，但业务层不得 include `stm32f*xx_hal*.h`/`LL_*`/CMSIS 头。
5. 模块之间禁止互相 include；共享逻辑必须上移 `common/`。
6. 编译期强制：CMake 按 target 链接依赖；`tools/check_layering.py` 扫描 include 关系与符号前缀，CI 失败即拒绝合并。

### 3.2 公共层与模块层

```
firmware/
├── common/                 # 三模块共用，与具体 MCU 无关
│   ├── core/               # ringbuf、mempool、event、stimer、log、assert、endian
│   ├── crypto/             # crc、xtea、sha256、random
│   ├── proto/              # frame、transport、router、pool、dispatch、tx
│   ├── osal/               # API + rtx 后端 + baremetal 后端
│   └── hal/                # 设备接口（vtable），不含寄存器
├── platform/               # MCU 相关：startup、clock、linker、CMSIS、寄存器定义
│   ├── stm32f3/            # AM
│   ├── stm32f0/            # FI
│   └── stm32f4/            # PM
├── hal/                    # 设备实现（官方 STM32Cube HAL/LL 适配）
│   ├── stm32f3/ stm32f0/ stm32f4/
│   └── mock/               # host SIL 与单测
├── modules/
│   ├── am/{board,domain,app}/
│   ├── fi/{board,domain,app}/
│   └── pm/{board,domain,app}/
├── targets/                # am_main.c / fi_main.c / pm_main.c
├── config/                 # common.h、am.h、fi.h、pm.h、wire_profiles.h
├── vendor/                 # STM32Cube HAL/LL、CMSIS、RTX、EasyFlash（pin 住）
├── tests/                  # unit、differential、sil、vectors、harness
└── docs/                   # 本目录的镜像/细化文档
```

`firmware/` 与现有目录的关系：

- `analysis/`、`exports/`、`reports/`、`shared/`：只读证据，不参与构建。
- `project/`：保留为 **reference oracle**；Phase 0 可改名为 `reference/`，但构建脚本与测试路径同步更新。
- `organized/`：参考源码，只被 `reference/` 编译；`firmware/` 不得 include 其中任何文件。

---

## 4. 功能域分解

### 4.1 共享域（三模块复用）

| 新模块 | 职责 | 来源（分类） |
|---|---|---|
| `common/core/ringbuf` | 字节/消息环形缓冲，SPSC/MPSC 变体 | `lib_protocol_fifo`、FRAME-LIBC 中的拷贝 |
| `common/core/mempool` | 静态 arena + 首次适配/合并，消息块分配 | `lib_msg_pool`、FI 堆、RTX box 分配 |
| `common/core/event` | 订阅表 + 每订阅者有界队列；ISR 安全发布 | 原 `event_publish/find/subscribe` |
| `common/core/stimer` | 1ms tick 软定时器数组/最小堆 | FI 20 槽定时器、AM/PM 定时逻辑 |
| `common/crypto/crc` | CRC8 `0x8C/0x77`、CRC16 `0x8408/0x1862`、PM 扩展 `0xFF/0xFFFF` | `lib_protocol_crypto` |
| `common/crypto/xtea` | XTEA-32-CBC、固定 key/IV、8B 块、零填充 | `lib_protocol_crypto` |
| `common/crypto/sha256` | PM Shell 动态密码 | `lib_sha256` |
| `common/proto/frame` | A/B 帧编解码、`0x5A` 容错、12-bit 长度、CRC 追加/校验 | `lib_protocol_frame` |
| `common/proto/transport` | CAN/UART 传输接口；FI CAN 分片/重组（20B 本地 RX 描述符）；PM 0xA5 扩展 | `lib_transport_can/uart` |
| `common/proto/router` | receiver 地址过滤、本机地址、广播 | `lib_dispatch`、`lib_transport_*` |
| `common/proto/pool` | 消息对象池、2000ms 超时、0x2C/0x1C 头 | `lib_msg_pool` |
| `common/proto/dispatch` | 静态命令表、二分查找、未命中错误码 | `lib_dispatch` |
| `common/proto/tx` | 发送队列、优先级、CAN/UART 刷出 | `lib_transport_*` |
| `common/osal` | task/mutex/sem/queue/tick/critical | FRAME-RTOS 的对外语义 |
| `common/hal` | 设备接口与 mock；真实实现适配官方 ST SPL（保真优先）/HAL/LL | FRAME-SPL 的对外语义 |

### 4.2 AM 域

| 新模块 | 职责 | 关键来源 |
|---|---|---|
| `modules/am/board/board_am` | 时钟、GPIO、CAN 过滤器、ADC/DMA、TIM PWM、FLASH 参数页 | `app_board` 14 |
| `modules/am/domain/adc_fft` | 4 路 ADC 双缓冲、512 点 FFT、32 bin 幅度、偏置/缩放 | `app_adc_fft` 20 |
| `modules/am/domain/attack_detect` | 通道差分 score≥5、慢速方差、5 拍去抖、事件 0x150/0x151 | `app_attack` 8 |
| `modules/am/domain/led` | 5 色表、呼吸、TIM3/4 CCR、LED 命令 0x100B–0x1102 | `app_led` 22 |
| `modules/am/domain/selftest` | boot 完整性、ADC 自采样、HardFault/CAN_SCE、0x1101 错误 | `app_board`/`app_cmd` 中的保护函数 |
| `modules/am/domain/params` | 出厂/用户参数页、magic/UID/CRC、默认表 | `app_params` 14 |
| `modules/am/app/cmd_am` | 31 条命令 handler（薄层） | `app_cmd` 57 |
| `modules/am/app/telemetry_am` | 0x100/0x150/0x151/0x240/0x350/0x100B… 周期与事件 | `app_can_business`、`app_cmd` |
| `modules/am/app/tasks_am` | RTX 任务表：taskinit/Attack_Detect/EffectLed/proto rx/tx | `frame_rtos` + `app_attack`/`app_led` |

### 4.3 FI 域

| 新模块 | 职责 | 关键来源 |
|---|---|---|
| `modules/fi/board/board_fi` | 时钟、GPIO、SPI1、EXTI、CAN 过滤器、FLASH 描述符页 | `app_board` 20 |
| `modules/fi/domain/rfid` | SPI 寄存器层、芯片初始化、10ms 轮询、读 UID、写块、碰撞重试、1000ms 重初始化 | `app_rfid` 29 |
| `modules/fi/domain/uid_queue` | 12 槽队列、去重、pop/add | `app_uid_queue` 2 |
| `modules/fi/domain/led` | PB3/4/5、PA0/1、0x2B 控制、500ms 交替 | `app_led` 3 |
| `modules/fi/domain/descriptor` | `0x08003800` 描述符、`0x08003C00` 配置、magic | `app_board`/`app_rfid` |
| `modules/fi/app/cmd_fi` | 10 条命令 handler | `app_cmd` 17 |
| `modules/fi/app/report_fi` | 0x1600 每 100ms、0x1500 每 500ms | `app_report` 1、`app_cmd` |
| `modules/fi/app/scheduler_fi` | 裸机主循环、10/100/500ms 软定时器、TIM2/TIM3 | `app_board`/`app_tasks` |

### 4.4 PM 域

| 新模块 | 职责 | 关键来源 |
|---|---|---|
| `modules/pm/board/board_pm` | 时钟/PLL、GPIO、ADC1+DMA2、CAN1/2、USART1/6/UART5、EXTI | `app_board_startup` 1 + `app_power` 中的板级 |
| `modules/pm/domain/power_sample` | 9 路 ADC 扫描、6 电压 10 点滑动平均、3 电流多项式修正、标定 | `app_power` 45 |
| `modules/pm/domain/protection` | 阈值/积分/回滞、过流锁存、短路 EXTI、2500ms 通信看门狗 | `app_power` |
| `modules/pm/domain/power_output` | PB0/1/2、bit10、0xFF 全关、日志 | `app_power` |
| `modules/pm/domain/can_motor` | CAN1/2 发送队列、RX 路由、0x1809 透传、0x1801 反馈 | `app_can_motor` 12 |
| `modules/pm/domain/easyflash_params` | EF 初始化、env 读写、`power_auto`/`cheakin_info`/`factory_fg` | `app_params` 10 |
| `modules/pm/domain/shell` | USART6 Shell、调试函数 ID、SHA-256/RNG 密码 | `app_shell_debug` 24 |
| `modules/pm/domain/autotest` | 通信自检/回环 | `app_autotest` 18 |
| `modules/pm/domain/power_state` | 0x1803/0x1805/0x1807 事件、0x2F 计数器 | `app_power`/`app_can_business` |
| `modules/pm/app/cmd_pm` | 31 条命令 handler | `app_cmd` 55 |
| `modules/pm/app/tasks_pm` | START/FLASH_OP/INTERFACE/INTERFACE_SEND/INTERFACE_EXT/POWER/DEBUG/EXTCAN_FORWARD/AUTOTEST | `app_tasks` 17 |

### 4.5 覆盖目标

| 模块 | 总行数 | 重建目标（DJI-APP + DJI-LIB） | 复用/剥离（FRAME） | UNKNOWN |
|---|---:|---:|---:|---:|
| AM | 445 | 210 | 235 | 0 |
| FI | 217 | 139 | 78 | 0 |
| PM | 687 | 332 | 340 | 15 |
| 合计 | 1349 | 681 | 653 | 15 |

> 上表为补丁后 `shared/45_FINAL_CLASSIFICATION.tsv` 的逐行归属（含 7 条 manifest-only）；`functions.tsv` 本身为 AM 441 / FI 216 / PM 685（合计 1342）。Phase 0 的 `FUNCTION_MAP.tsv` 以 1349 行为准。

Phase 0 交付 `docs/FUNCTION_MAP.tsv`，一行一个反编译函数：

```
addr  module  old_name  classification  confidence  new_file  new_symbol
disposition  feature_ids  test_ids  gap_id  notes
```

> `FUNCTION_MAP.tsv` 的列定义以 `TRACEABILITY.md` §1.2 为准；`ARCHITECTURE.md`/`MIGRATION_PLAN.md` 只引用，不另立 schema。

`disposition` 取值：`reimplement`、`vendor`、`drop-dead`、`hardware-only`、`open`。覆盖率闸门要求 681 个重建目标全部有归属，且每个 `reimplement` 至少有一个测试或差分用例。

---

## 5. 关键机制设计

### 5.1 组合根与显式上下文

不使用 2000+ 全局宏；每个模块有唯一的组合根，依赖以 `const` 指针注入，初始化后只读。

```c
/* common/context.h */
typedef struct rm_ctx {
    const rm_board_t      *board;    /* 板级描述：引脚、通道、容量、默认参数 */
    const rm_hal_t        *hal;      /* 设备虚表：真实 或 mock */
    rm_osal_t             *osal;     /* RTX 或裸机后端实例 */
    rm_bus_t              *bus;      /* 事件总线 */
    rm_timer_mgr_t        *timers;   /* 软定时器 */
    rm_proto_t            *proto;    /* 帧/传输/池/分发 */
    rm_param_store_t      *params;   /* 参数持久化后端 */
} rm_ctx_t;

/* 模块专属上下文：common 头部 + 模块域状态（静态分配） */
typedef struct am_app {
    rm_ctx_t               base;
    am_attack_state_t      attack;
    am_led_state_t         led;
    am_param_state_t       params;
    /* ... */
} am_app_t;
```

规则：

- 所有状态在 `main` 的静态存储区或 `static` 实例中，初始化后不再 `malloc`。
- 禁止跨模块共享可变全局；需要共享的只读表放 `const`。
- 每个模块的 `targets/<m>_main.c` 是唯一组合根：构造静态实例 → 初始化 L0/L1/L2/L3 → 启动任务/主循环。

### 5.2 OSAL 与任务拓扑

`rm_osal` API（业务只依赖这些）：

```c
typedef struct rm_osal_ops {
    rm_err_t (*init)(void);
    rm_err_t (*task_create)(rm_task_t *t, const rm_task_cfg_t *cfg);
    rm_err_t (*task_start)(void);
    void     (*delay_ms)(uint32_t ms);
    rm_err_t (*mutex_create)(rm_mutex_t *m);
    rm_err_t (*mutex_lock)(rm_mutex_t *m, uint32_t timeout_ms);
    rm_err_t (*mutex_unlock)(rm_mutex_t *m);
    rm_err_t (*sem_create)(rm_sem_t *s, uint32_t initial);
    rm_err_t (*sem_wait)(rm_sem_t *s, uint32_t timeout_ms);
    rm_err_t (*sem_post)(rm_sem_t *s);
    rm_err_t (*queue_create)(rm_queue_t *q, void *storage, size_t item_size, size_t depth);
    rm_err_t (*queue_send)(rm_queue_t *q, const void *item, uint32_t timeout_ms);
    rm_err_t (*queue_recv)(rm_queue_t *q, void *item, uint32_t timeout_ms);
    uint32_t (*tick_get)(void);
    void     (*critical_enter)(rm_irq_state_t *state);
    void     (*critical_exit)(rm_irq_state_t state);
} rm_osal_ops_t;
```

- **RTX 后端**（AM/PM）：保真基线映射 CMSIS_5 中的 **RTX4**（`rt_tsk_create`/`rt_mbx_*`/`rt_sem_*`/`rt_tmr_*`），与原厂同源；RTX5（`osThreadNew`/`osMutex*`/`osSemaphore*`/`osMessageQueue*`）作为验证通过后的可选升级。任务优先级、栈大小、周期按报告中的原厂值配置；业务不直接调用 RTX API。
- **裸机后端**（FI）：任务退化为周期工作项（`rm_work_item_t`），由主循环按 10/100/500ms 调度；信号量退化为事件标志；队列为 ISR 安全 SPSC 环形缓冲；临界区用 `PRIMASK` 保存/恢复。
- **ISR 约定**：ISR 只做清标志、读数据、投递队列/事件；禁止在 ISR 中调用阻塞 API、打印、长循环。

任务拓扑（保持原厂周期/优先级语义）：

| 模块 | 任务/工作项 | 触发 | 职责 |
|---|---|---|---|
| AM | `taskinit` | 一次 | 协议/板级/LED 初始化，发 0x100B–0x1102 |
| AM | `Attack_Detect` | 500ms + ADC DMA 半满 | 采样、FFT、判定、事件 |
| AM | `EffectLed` | 周期 tick | 灯效状态机、CCR 更新、0x350 |
| AM | `proto_rx` / `proto_tx` | CAN IRQ + 队列 | 收包、分发、发送 |
| FI | `main_loop` | 1ms tick | 10ms RFID 轮询、100ms 0x1600、500ms 0x1500 |
| FI | `soft_timer` | TIM3 1ms | 20 槽定时器、RFID 重初始化 |
| FI | `can_rx` | CAN IRQ | CAN 帧组装为本地描述符、投递 |
| PM | `START` | 一次 + 500ms | 初始化、0x1500、创建 8 任务 |
| PM | `INTERFACE` | 队列/IRQ | USART1 收包→分发 |
| PM | `INTERFACE_SEND` | 队列 | 发送队列→DMA |
| PM | `INTERFACE_EXT` | 队列 | 0xA5 CAN 扩展协议 |
| PM | `POWER` | 周期 | ADC/保护/输出状态 |
| PM | `FLASH_OP` | 队列 | EF 表打印、参数写 |
| PM | `DEBUG` | Shell | 调试函数、密码 |
| PM | `EXTCAN_FORWARD` | 事件 | 0x1807 转发 |
| PM | `AUTOTEST` | 周期 | 通信自检/回环 |

锁顺序（防死锁）：`proto` → `domain` → `event` → `hal/param`；持锁期间禁止回调未知订阅者、禁止阻塞 I/O、禁止打印。

### 5.3 协议栈参数化（一套代码，三套 profile）

```c
typedef struct rm_wire_profile {
    /* A 帧字段偏移；PM 整体 -1 */
    uint8_t  a_len_off, a_seq_off, a_robot_off, a_receiver_off, a_sender_off, a_cmd_off;
    uint8_t  a_crc8_off, a_payload_off;
    /* B 帧字段偏移；三模块一致 */
    uint8_t  b_len_off, b_crc8_off, b_robot_off, b_receiver_off, b_sender_off;
    uint8_t  b_seq_off, b_flags_off, b_cmd_off, b_payload_off;
    uint16_t max_frame_len;          /* 0x200 */
    /* FI 的 20B 结构是 transport 本地 RX 描述符，不进入 wire profile */
    bool     a5_ext;                 /* PM: 0xA5 扩展帧 */
    uint16_t a5_crc8_init, a5_crc16_init;
} rm_wire_profile_t;

extern const rm_wire_profile_t rm_wire_am;
extern const rm_wire_profile_t rm_wire_fi;
extern const rm_wire_profile_t rm_wire_pm;
```

- `frame_codec` 只做偏移计算、CRC、XTEA、长度校验，不出现 `#ifdef AM/FI/PM`。
- `transport` 接口：

```c
typedef struct rm_transport_ops {
    rm_err_t (*init)(rm_transport_t *t, const rm_transport_cfg_t *cfg);
    rm_err_t (*send)(rm_transport_t *t, const uint8_t *data, size_t len);
    size_t   (*read)(rm_transport_t *t, uint8_t *buf, size_t cap);
    void     (*poll)(rm_transport_t *t);
} rm_transport_ops_t;
```

  - `transport_can`：经典帧、过滤器、TX/RX 队列；FI 发送按 8B/帧分片，接收将 CAN ID/flags/DLC/data 组装成 20B **本地 RX 描述符**（`+0` 目的 ID、`+0xA` DLC、`+0xB` 数据），再按 ID 重组为协议字节流；不是线上私有头。
  - `transport_uart`：USART1 DMA/IDLE 中断、流式重组；PM 的 A 帧偏移由 profile 决定。
  - PM 的 0xA5 扩展帧作为独立 `transport_can_ext` 或 `proto_a5` 子模块，不污染 A/B codec。
- 地址过滤、消息池、分发保持原语义：receiver type `0xFF`/本机；id 高 3 位 `==7`/同 type；低 5 位 `==0x1F`/同 id；池 0x2C+len（AM/PM）/0x1C+len（FI）；超 0x200 拒绝；2000ms 超时；错误码 0x0F/0x10/0x17/0x1C/0x1D/0x1E/0x19。
- 命令表：

```c
typedef struct rm_cmd_entry {
    uint16_t cmd_id;
    uint16_t max_len;
    rm_err_t (*handler)(rm_ctx_t *ctx, const rm_frame_t *frame);
    uint8_t  flags;   /* ACK/加密/仅工厂 等 */
} rm_cmd_entry_t;

/* 每模块一张 const 表，按 cmd_id 升序；二分查找 */
```

- 输入解码统一走 `common/core/endian.h` 的 `rm_get_be16/le16/le32/le_f32` 与 `wire_read_*`，禁止 `*(uint32_t *)p` 强转；所有 payload 先校验 `len` 再读。

### 5.4 消息池、事件与软定时器

- `rm_mempool`：静态 arena + 首次适配 + 相邻块合并；API `init/alloc/free/usage/high_water`。容量按模块预算配置；host 上启用 redzone/poison 检测。
- 协议池在 mempool 之上实现 `rm_msg_t`（对象头 0x2C/0x1C、状态、序号、超时），保持线上/对象语义等价；池空返回 0x0F。
- `rm_bus`：静态订阅表（最多 N 个订阅者），每个订阅者有固定深度环形队列；`publish` 拷贝 payload，队满按策略丢弃并计数；ISR 只写 SPSC 队列，不执行回调。
- `rm_stimer`：固定槽数组（FI 20 槽、AM/PM 按需），1ms tick；回调只置标志/投递事件；支持周期/单次、启停、剩余时间查询。

### 5.5 HAL 与板级

业务层只看到 `rm_hal_*` 接口；真实实现是**官方 STM32 SPL（保真优先）或 STM32Cube HAL/LL 的薄适配层**，vendor 源码不修改。

HAL 接口（`common/hal/*.h`）：

| 接口 | 能力 |
|---|---|
| `hal_gpio` | init、write、read、toggle、irq 配置、去抖 |
| `hal_can` | init、filter、send、recv、IRQ 回调 |
| `hal_adc_dma` | 多通道扫描、DMA 半满/全满回调、校准 |
| `hal_spi` | init、transfer、CS 控制 |
| `hal_tim_pwm` | init、set duty、start/stop |
| `hal_flash` | read、erase page、program word/halfword、lock/unlock |
| `hal_uart` | init、write、read、IRQ/DMA |
| `hal_exti` | init、clear pending、回调 |
| `hal_watchdog` | init、feed |
| `hal_clock` | init、get freq |
| `hal_rng` | PM Shell 动态密码 |

实现规则：

- `hal/stm32f3|f0|f4`：优先调用与原厂同源的 ST SPL；SPL 不支持的外设用 ST HAL/LL（初始化 HAL、热路径/位级 LL）。具体选型见 `docs/SUPPLY_CHAIN.md` §3。
- `hal/mock`：内存队列、虚拟时钟、可注入的 ADC/SPI/CAN/EXTI/FLASH，供 host SIL/差分使用。
- 适配层负责：类型转换、错误码映射、IRQ 回调、超时/重试、看门狗喂狗；不承载业务逻辑。
- 业务层禁止 include `stm32f*xx_hal*.h`、`LL_*`、CMSIS device 头；通过 `tools/check_layering.py` 强制。
- `board_<module>` 只包含板级描述（引脚、通道映射、默认参数、容量、任务表），不含业务逻辑。
- 每个 `rm_hal_*` API 有原厂行为契约（输入、输出、时序、错误码）与寄存器轨迹测试；见 `docs/TRACEABILITY.md` §2.3。
- vendor 配置头（`stm32f*xx_hal_conf.h`）与 MSP 回调由我们维护，放在 `hal/`/`platform/`，不属于 vendor 源码。

### 5.6 持久化

统一接口：

```c
typedef struct rm_param_store_ops {
    rm_err_t (*init)(rm_param_store_t *s);
    rm_err_t (*load)(rm_param_store_t *s, void *buf, size_t len);
    rm_err_t (*save)(rm_param_store_t *s, const void *buf, size_t len);
    rm_err_t (*erase)(rm_param_store_t *s);
    bool     (*is_valid)(const void *buf, size_t len);
} rm_param_store_ops_t;
```

- **AM**：双页（出厂 `0x0801E000`、用户 `0x0801F800`）；用户页 `0xE0` 字节（224 B），magic/UID/CRC 校验；保留原字段偏移与默认表；写入前擦页、写后回读校验。
- **FI**：描述符页 `0x08003800`（读 `0x1F` 字节/写 `0x1F` 字）、配置块 `0x08003C00`（`0x28` 字节 = 40 B）；magic `0x5DFF09E4`；擦写锁与掉电保护。
- **PM**：使用 pin 住的 EasyFlash；保留原 env key 名、类型、默认值；`power_auto`（`0x25` 字节 = 37 B，magic `0xA5`@+0x22、`factory_fg '$'`@+0x24）、`cheakin_info`、`factory_fg` 的语义不变；提交采用 EF 原子写。
- 所有持久化结构使用固定宽度类型 + 显式 endian + 版本字段 + 长度字段；`RM_STATIC_ASSERT` 校验结构大小。

### 5.7 健壮性与安全

- **端序/对齐**：所有线上/持久化访问走 `memcpy` 内联原语；Cortex-M0 也不触发未对齐异常。
- **边界**：每个 handler 先校验 `payload_len` 与最小/最大值；解码器对 `0x5A` 容错、12-bit 长度、最大 `0x200`；所有数组索引做范围检查。
- **错误返回**：`rm_err_t` 统一；禁止静默 `return 0`；协议错误码单独映射（0x0F/0x10/0x17/0x1C/0x1D/0x1E/0x19）。
- **CRC/加密**：软件实现优先（确定性、可测）；硬件 CRC/RNG 只在 PM Shell 等非关键路径可选。
- **看门狗**：AM boot 完整性检查、PM 通信看门狗 2500ms、各模块独立 WDT 初始化与喂狗策略；看门狗任务必须监控所有任务心跳。
- **故障路径**：HardFault/BusFault/UsageFault 记录到保留 RAM 或错误日志（若硬件支持），并安全关闭输出；AM PA11/PA12 故障指示、PM 短路锁存保持原语义。
- **编译期约束**：C11、`-Wall -Wextra -Werror -Wconversion -Wshadow -Wstrict-prototypes`；`RM_STATIC_ASSERT`；禁止 VLA、隐式函数声明、未对齐强转、初始化后 `malloc`。
- **静态检查**：host `ASan/UBSan`、`clang-tidy`、`cppcheck --enable=all`、GCC `-fanalyzer`；ARM `-fstack-usage` + `puncover`/脚本生成栈预算报告。

### 5.8 命名与代码规范

- 公共符号 `rm_`；AM/FI/PM 专属 `am_`/`fi_`/`pm_`；类型 `_t`；常量 `k_` 或 `RM_` 宏；全局 `g_`（尽量少）；指针 `p_`/`pp_`。
- 函数名 `<domain>_<verb>_<object>`；回调 `_cb`；ISR `_isr`。
- 公共头 `include/rm/...`；私有头 `src/**/internal.h`；模块间只通过公共头。
- 一个 `.c` 对应一个职责；禁止 `misc.c`；单文件超过 800 行需拆分评审。
- 所有外部输入（帧、Flash、Shell）视为不可信；所有输出（帧、GPIO、Flash）做范围/状态校验。

---

## 6. 构建与工具链

### 6.1 CMake 目标矩阵

| Target | 用途 | 编译环境 | 链接 |
|---|---|---|---|
| `rm_common` | L1/L2 公共库 | host + ARM | 无 HAL 实现 |
| `rm_hal_mock` | host 虚拟设备 | host | `rm_common` 接口 |
| `rm_platform_<mcu>` | startup/clock/vector/linker | ARM | CMSIS |
| `rm_hal_<mcu>` | 真实外设 | ARM | `rm_platform_<mcu>` |
| `rm_module_<m>` | board+domain+app | host/ARM | `rm_common` + HAL |
| `rm_<m>_host` | SIL/单测/差分 | host | `rm_hal_mock` |
| `rm_<m>.elf` | 固件 | ARM | 真实 HAL + platform |

CMake options：

```
RM_TARGET=am|fi|pm          # 默认全部 host
RM_BUILD_HOST=ON
RM_BUILD_ARM=OFF
RM_BUILD_TESTS=ON
RM_SANITIZE=address,undefined
RM_WERROR=ON
RM_COVERAGE=ON
```

### 6.2 工具链与 vendor

- **ARM GCC**：`arm-none-eabi-gcc`（建议 ARM GNU Toolchain 13.x，pin 版本）。
  - AM：`-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard`
  - FI：`-mcpu=cortex-m0 -mthumb -mfloat-abi=soft`
  - PM：`-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard`
- **Vendor（pin 住，不修改源码）**：
  - `vendor/stm32-spl/<family>/`：官方 STM32 SPL（与原厂同源，保真优先）。
  - `vendor/stm32cube/<family>/`：官方 STM32Cube HAL/LL（BSD-3-Clause）+ CMSIS Device（Apache-2.0），SPL 不支持时使用。
  - `vendor/cmsis-rtx/`：CMSIS-RTX（RTX4 为 AM/PM 保真基线；RTX5 可选），Apache-2.0。
  - `vendor/easyflash/`：EasyFlash 4.0.0（MIT），PM 参数持久化。
  - `vendor/cmsis-dsp/`（可选）：若 FFT 差分通过则启用，Apache-2.0。
  - 记录版本、来源、SHA256、license 到 `vendor.lock`、`UPSTREAM.md`、`THIRD_PARTY_NOTICES.md`；禁止修改 vendor 源码，补丁放 `vendor/patches/` 并在文档登记。
- **GPL 代码**：`RoboMaster/RoboRTS-Firmware`（GPL-3.0-or-later）、`libopencm3`（GPL-3.0）可直接用，但整包按 GPL-3.0 发布，代码集中 `vendor/gpl/`；详见 `docs/SUPPLY_CHAIN.md`。
- **链接脚本**：按 §2.2 固定 FLASH/RAM 区间；保留 `__attribute__((section))` 用于参数页/保留 RAM；输出 `.map` 与 size 报告。
- **内存预算**：AM Flash ≤ 100 KiB（`0x08005000–0x0801E000`；增长目标 ≤ 原镜像 +20%）、RAM ≤ 32 KiB；FI Flash ≤ 16 KiB（`0x08004000–0x08008000`）、RAM ≤ 6 KiB；PM Flash ≤ 128 KiB（`0x08020000–0x08040000`）、RAM ≤ 128 KiB。CI 生成 `size_report.txt`，超预算失败；链接脚本对每个可加载段/`.data` 初值做分区断言。
- **FI 余量极紧**：原镜像 14,696 B，对 16 KiB 窗口仅余约 1.7 KiB（若 `0x08007C00` 末页保留则更少）。G0 必须确认末页归属与可擦除范围；Phase 1 以 size 预算驱动裁剪，优先复用 SPL、按需只 vendor 使用到的 HAL 文件。

### 6.3 目录入口

```
firmware/
├── CMakeLists.txt
├── cmake/{toolchains,warnings,sanitizers,coverage}.cmake
├── config/{common.h,am.h,fi.h,pm.h,wire_profiles.h}
├── include/rm/{types.h,errno.h,config.h,core,crypto,proto,hal,osal,domain,app}
├── src/
│   ├── common/{core,crypto,proto,osal,hal}
│   ├── platform/{stm32f3,stm32f0,stm32f4}
│   ├── hal/{stm32f3,stm32f0,stm32f4,mock}
│   ├── modules/{am,fi,pm}/{board,domain,app}
│   └── targets/{am_main.c,fi_main.c,pm_main.c}
├── vendor/                 # STM32Cube HAL/LL、CMSIS、RTX、EasyFlash（pin 住）
├── vendor.lock             # 组件/ref/commit/license/SHA256
├── THIRD_PARTY_NOTICES.md  # MIT/BSD/Apache 归属声明
├── tools/fetch_vendor.sh   # 按 vendor.lock 拉取并校验
├── tests/{unit,differential,sil,vectors,harness}
├── tools/{check_layering.py,license_scan.sh,size_report.py,stack_report.py,wire_gen.py}
└── docs/
```

---

## 7. 验证体系

### 7.1 测试金字塔

| 层级 | 内容 | 环境 | 闸门 |
|---|---|---|---|
| L1 编译期 | 警告、静态断言、include 分层检查、size 预算 | host/ARM | 0 warning / 0 violation |
| L2 单元 | CRC/XTEA/frame/pool/ringbuf/event/stimer/endian；域纯函数（FFT、功率换算、积分器） | host + ASan/UBSan | 行覆盖率 ≥ 90%（common），≥ 80%（domain） |
| L3 差分 | 新实现 vs `reference` 反编译库：逐函数/逐拍/逐寄存器写比对 | host + shadow MMIO | 所有 `reimplement` 函数有差分用例或豁免记录 |
| L4 SIL | 完整固件 + `hal/mock` + 虚拟时钟；命令/遥测/故障场景回放 | host | 场景 100% 通过；帧字节/周期/状态一致 |
| L5 QEMU/Renode | 启动、向量表、RTOS 调度、WDT、无 HardFault | QEMU `netduinoplus2`（PM）/ Renode（评估） | smoke 通过 |
| L6 HIL | 真实板卡：CAN/UART、ADC 注入、RFID 卡、电源保护 | 台架 | 验收用例通过 |

### 7.2 参考预言机（Reference Oracle）

- 将 `project/` 构建为 `librm_<fw>_ref.a`（当前 12/12 测试已可用），保留反编译符号与 shadow MMIO。
- 差分 harness：
  1. 为参考与重建分别建立上下文/内存镜像；
  2. 注入相同输入向量（帧、ADC 采样、SPI 响应、寄存器初值）；
  3. 运行固定步数/事件序列；
  4. 比较返回值、输出缓冲、SRAM 快照、MMIO 写序列、事件/队列状态；
  5. 浮点默认按位比较；对 FFT/功率等允许 `eps` 并在用例中声明理由。
- 反编译参考使用绝对地址，host 上通过 `mmap(MAP_FIXED)` 映射固定 RAM/外设影子；测试进程使用 `setarch -R` 或禁用 ASLR 以避免冲突。
- 差分用例按函数组组织：`tests/differential/<module>/<group>.c`；每个用例声明覆盖的 `FUNCTION_MAP` 行号。

### 7.3 Golden vectors 与场景

- 协议：每个命令 ID × A/B 帧 × 三套 profile 的标准字节流、CRC、XTEA 密文；含边界长度（0、1、最大、超长）。
- AM：ADC 4×512 采样集 → FFT 32 bin → score/去抖状态；LED 效果序列；参数页读写。
- FI：RFID 命令/响应轨迹（`8F 91 3D`、读 UID、写块、碰撞、重试、超时）；UID 队列去重/满队列；描述符页读写。
- PM：9 路 ADC → 电压/电流 → 10 点平均/多项式 → 过流积分/回滞/锁存；短路 EXTI；EasyFlash env 读写；0xA5 扩展帧。
- 场景：上电初始化、命令风暴、遥测周期、断链/看门狗、错误注入、参数损坏恢复。
- 向量以 JSON/C 数组存 `tests/vectors/`，由 `wire_gen.py` 可重复生成；禁止手写不可追溯的期望值。

### 7.4 QEMU/Renode 与 HIL 的定位

- QEMU stock 没有 STM32F303/F042 完整机器模型；`netduinoplus2` 可覆盖 PM 的 STM32F405 启动/RTOS 冒烟，AM/FI 需要 Renode 平台或后续自建 QEMU 机器。
- 因此**行为验收以 host SIL + 差分为主**；QEMU/Renode 只验证启动、链接、RTOS、WDT、无 fault。
- HIL 作为最终验收：CAN 分析仪、USART、ADC 信号注入、RFID 卡片、可编程电源；记录原始报文与波形。

### 7.5 闸门

| Gate | 条件 |
|---|---|
| G0 基线 | `reference` 构建通过、12/12 测试通过、FUNCTION_MAP 完成、wire spec 冻结、golden vectors 入库 |
| G1 L0/L1 | host 单测 + ASan/UBSan 全绿；common 覆盖率 ≥ 90%；分层检查通过 |
| G2 L2 | 三套 profile 的帧/CRC/XTEA/池/分发差分 100%；错误码路径覆盖 |
| G3 域 | AM FFT/判定、FI RFID、PM 功率/保护差分通过；浮点容差记录 |
| G4 SIL | 三模块全场景回放通过；时序/周期/状态一致；无泄漏/越界 |
| G5 ARM | 三目标 ARM 构建、size 预算、QEMU/Renode smoke、栈水位报告 |
| G6 HIL | 台架验收用例通过；长跑 ≥ 24h 无故障 |

---

## 8. 分阶段实施计划

| 阶段 | 交付 | 验收 |
|---|---|---|
| **Phase 0 行为基线冻结** | `FUNCTION_MAP.tsv`（681 行重建目标 + 653 行 FRAME 归属 + 15 行 UNKNOWN）、`WIRE_SPEC.md`、命令/遥测矩阵、内存/参数布局表、`reference` 构建与 golden vectors、30 条 OPEN 跟踪表 | G0 |
| **Phase 1 骨架与 L0/L1** | `firmware/` CMake（host+ARM）、config、platform 骨架、hal/mock、core/crypto、单元测试 | G1 |
| **Phase 2 L2 协议栈** | frame profiles、transport CAN/UART、FI 分片/重组、PM 0xA5、pool/router/dispatch/tx；三 profile 差分 | G2 |
| **Phase 3A FI 试点** | board_fi、rfid、uid_queue、led、descriptor、cmd_fi、report_fi、scheduler_fi；SIL + 差分 | G3/G4（FI） |
| **Phase 3B AM** | board_am、adc_fft、attack_detect、led、selftest、params、cmd_am、tasks_am | G3/G4（AM） |
| **Phase 3C PM** | board_pm、power_sample、protection、power_output、can_motor、easyflash_params、shell、autotest、cmd_pm、tasks_pm | G3/G4（PM） |
| **Phase 4 集成与 ARM** | OSAL RTX/裸机、任务表、看门狗、完整 SIL、ARM 构建、QEMU/Renode smoke、size/栈报告 | G5 |
| **Phase 5 验收切换** | HIL、长跑、故障注入、文档、`reference` 退役为测试 oracle | G6 |

实施顺序理由：FI 最小（216 函数、裸机、6KB RAM），适合验证分层/协议/差分方法；AM 居中；PM 最大且任务/协议/EF 最复杂，放在公共层稳定之后。公共 L1/L2 与三模块并行开发，但每阶段必须过闸门。

---

## 9. 风险与未决问题

| 风险/未决 | 影响 | 缓解 |
|---|---|---|
| 30 条 `[OPEN]`（AM scatter 源、CAN 位时序、FI RFID 型号、PM CAN 扩展 CRC 种子、RTX ABI 等） | 行为无法完全复现 | Phase 0 建跟踪表；代码中以配置/适配器隔离；HIL 测量补证；无法补证处标注 `[INFERRED]` 并加运行时容差 |
| FFT/功率浮点差异 | 判定阈值/保护动作偏差 | 差分用例允许声明 `eps`；优先复刻运算顺序；必要时用整数/定点重写并重新标定 |
| RTX4/RTX5 选型差异 | 任务周期/优先级语义偏差 | 保真基线用 CMSIS_5 中的 RTX4（与原厂同源）；RTX5 仅在调度轨迹验证通过后升级；SIL 虚拟时钟 + HIL 测量 |
| SPL/HAL/LL 选型与行为差异 | 外设时序/标志语义偏差 | 优先 SPL（与原厂同源）；SPL 不支持处用 HAL/LL，并做寄存器轨迹比对；HIL 示波器/逻辑分析仪；差异登记 `DIFFERENCES.md` |
| 复用代码跨平台移植 bug | F407/F4 代码移植到 F303/F042 后时序/外设不匹配 | 只复用通用组件；逐外设/逐函数移植 + 差分 + HIL；不假设“能编译就能跑” |
| GPL 代码混入闭源目录 | 许可证/维护边界混乱 | 若用 GPL，整包 GPL-3.0，GPL 代码集中 `vendor/gpl/`；CI 许可证扫描 |
| QEMU 无 F303/F042 机器 | 无法整机仿真 | host SIL 为主；Renode/自建 QEMU 作为后续增强；PM 用 netduinoplus2 冒烟 |
| FI 16 KiB Flash / 6 KiB RAM、AM 32 KiB RAM 预算 | 静态池/栈/代码超限 | Phase 0 统计峰值；FI 末页归属确认；静态池分档；栈水位；size CI；优先复用 SPL/裁剪 HAL |
| EasyFlash 兼容性 | 旧参数丢失/损坏 | 使用 pin 的 EasyFlash 原库；保留 key/类型；读写回环与掉电注入测试 |
| 参考 oracle 自身 partial | 差分基准可能有错 | 复核修正优先；关键路径 HIL 交叉验证；差分失败先裁决参考 |
| 反编译函数边界/参数错误 | 差分假阴性 | 以 `EXPORT_PATCH_2026-12-02` 后结论为准；逐函数映射与评审 |

---

## 10. 决策记录（ADR）

| ADR | 决策 | 文件 |
|---|---|---|
| ADR-0001 | 框架供应链边界：复用优先；vendor 官方 ST SPL/HAL/LL、CMSIS-RTX、EasyFlash；重建 DJI-LIB/APP/板级 | `docs/adr/0001-framework-boundary.md` |
| ADR-0002 | 一套协议栈 + 三套 wire profile，禁止三份复制 | `docs/adr/0002-protocol-profiles.md` |
| ADR-0003 | OSAL 双后端（RTX4/RTX5 / 裸机），业务不直接调用 RTOS | `docs/adr/0003-rtos-abstraction.md` |
| ADR-0004 | `project/` 作为参考预言机；功能等价而非二进制等价 | `docs/adr/0004-reference-oracle.md` |
| ADR-0005 | 复用优先：能用成熟实现就用；GPL 代码整包 GPL-3.0；协议/业务等价移植 + 差分 | `docs/adr/0005-reuse-first.md` |

供应链与覆盖方法另见 `docs/SUPPLY_CHAIN.md`、`docs/TRACEABILITY.md`。

---

## 附录 A：分析模块 → 新模块映射

| 分析模块 | 函数数 | 新归属 |
|---|---:|---|
| `app_adc_fft` / `app_attack` | 20 / 8 | `modules/am/domain/{adc_fft,attack_detect}` + `common/core/dsp` |
| `app_board` (AM) | 14 | `modules/am/board` + `platform/stm32f3` |
| `app_can_business` | 4 | `modules/am/app/telemetry_am`/`cmd_am` |
| `app_cmd` (AM) | 57 | `modules/am/app/cmd_am` + `telemetry_am` |
| `app_led` (AM) | 22 | `modules/am/domain/led` |
| `app_params` (AM) | 14 | `modules/am/domain/params` + `common/core/param_store` |
| `app_board` (FI) | 20 | `modules/fi/board` + `platform/stm32f0` |
| `app_rfid` | 29 | `modules/fi/domain/rfid` |
| `app_uid_queue` | 2 | `modules/fi/domain/uid_queue` |
| `app_led` (FI) | 3 | `modules/fi/domain/led` |
| `app_cmd` (FI) | 17 | `modules/fi/app/cmd_fi` |
| `app_report` | 1 | `modules/fi/app/report_fi` |
| `app_power` | 45 | `modules/pm/domain/{power_sample,protection,power_output}` |
| `app_can_motor` | 12 | `modules/pm/domain/can_motor` |
| `app_params` (PM) | 10 | `modules/pm/domain/easyflash_params` |
| `app_shell_debug` | 24 | `modules/pm/domain/shell` |
| `app_autotest` | 18 | `modules/pm/domain/autotest` |
| `app_tasks` | 17 | `modules/pm/app/tasks_pm` + `common/osal` |
| `app_cmd` (PM) | 55 | `modules/pm/app/cmd_pm` + `domain/power_state` |
| `app_can_business` (PM) | 14 | `modules/pm/domain/can_motor`/`power_state` |
| `lib_protocol_*` / `lib_msg_pool` / `lib_dispatch` | AM 70、FI 66、PM 132（模块汇总） | `common/{proto,core}` |
| `lib_transport_can/uart` | AM 14、FI 3、PM 25 | `common/proto/transport` + `hal/can|uart` |
| `lib_sha256` (PM) | 5 | `common/crypto/sha256` |
| `frame_*` | AM 231、FI 77、PM 338（模块汇总） | `vendor/` + `platform/` + `hal/`（不重建） |
| `unknown` (PM) | 15 | Phase 0 裁决：重建/丢弃/硬件专用 |

> 计数以补丁后 `shared/45_FINAL_CLASSIFICATION.tsv` 为准；Phase 0 逐行落到 `FUNCTION_MAP.tsv`。

## 附录 B：关键参考

- `reports/FINAL_report.md` §1–§5：平台、协议、业务链、命令接口。
- `reports/AM_report.md` §4/§6：FFT、击打判定、LED、参数页。
- `reports/FI_report.md` §5/§6：RFID 事务、UID 队列、描述符。
- `reports/PM_report.md` §5/§6：电源采样、保护、CAN 电机、EasyFlash。
- `shared/20_PROTOCOL_SHARED.md`：三模块协议底账（注意 B 帧 cmd 偏移以报告修正为准）。
- `reports/EXPORT_PATCH_2026-12-02.md`：补丁后函数/边界/分类。
- `rebuild_mc02/docs/` 与 `app/include/rm/`：分层、上下文、表驱动、验证范本。
