# 设计文档索引

AM / FI / PM 固件功能重建的架构与实施文档。

| 文档 | 内容 |
|---|---|
| [`ARCHITECTURE.md`](ARCHITECTURE.md) | 工业级五层架构、目录布局、功能域分解、协议参数化、OSAL/HAL/持久化/验证设计 |
| [`SUPPLY_CHAIN.md`](SUPPLY_CHAIN.md) | 框架供应链来源、许可证、可直用/需适配/等价移植/仅参考清单、SPL/HAL/LL 选型 |
| [`TRACEABILITY.md`](TRACEABILITY.md) | 功能不遗漏与行为等价性保证：三层清单、七类证据（E1–E7）、覆盖率闸门、差异/OPEN 管理 |
| [`MIGRATION_PLAN.md`](MIGRATION_PLAN.md) | 绞杀者式分阶段实施计划（Phase 0–5）、任务清单与闸门 G0–G6 |
| [`adr/0001-framework-boundary.md`](adr/0001-framework-boundary.md) | 框架供应链边界：vendor 官方 STM32Cube HAL/LL、CMSIS-RTX、EasyFlash；重建 DJI-LIB/APP |
| [`adr/0002-protocol-profiles.md`](adr/0002-protocol-profiles.md) | 一套协议栈 + 三套 wire profile |
| [`adr/0003-rtos-abstraction.md`](adr/0003-rtos-abstraction.md) | OSAL 双后端（RTX4 保真 / RTX5 可选 / 裸机） |
| [`adr/0004-reference-oracle.md`](adr/0004-reference-oracle.md) | 参考预言机与功能等价验收 |
| [`adr/0005-reuse-first.md`](adr/0005-reuse-first.md) | 复用优先、降低重写 bug 风险；GPL 代码整包 GPL-3.0 |
| [`reviews/2026-12-03-codex-architecture-review.md`](reviews/2026-12-03-codex-architecture-review.md) | 设计复核：sound with changes；P0 已修正，P1 待裁决 |
| [`reviews/2026-12-03-codex-implementation-review-round1.md`](reviews/2026-12-03-codex-implementation-review-round1.md) | 实现复核第 1 轮：not sound；P0/P1 已修复 |
| [`reviews/2026-12-03-codex-implementation-review-round2.md`](reviews/2026-12-03-codex-implementation-review-round2.md) | 实现复核第 2 轮：not sound；P0/P1 已修复 |
| [`reviews/2026-12-03-codex-implementation-review-round3.md`](reviews/2026-12-03-codex-implementation-review-round3.md) | 实现复核第 3 轮：not sound；P0 与主要 P1 已修复 |
| [`reviews/2026-12-03-codex-implementation-review-round4.md`](reviews/2026-12-03-codex-implementation-review-round4.md) | 实现复核第 4 轮：not sound；P0/P1 已修复 |
| [`reviews/2026-12-03-codex-implementation-review-round5.md`](reviews/2026-12-03-codex-implementation-review-round5.md) | 实现复核第 5 轮：not sound；P0/P1 已修复 |
| [`reviews/2026-12-03-codex-implementation-review-round6.md`](reviews/2026-12-03-codex-implementation-review-round6.md) | 实现复核第 6 轮：not sound；P0/P1 已修复 |
| [`reviews/2026-12-03-codex-implementation-review-round7.md`](reviews/2026-12-03-codex-implementation-review-round7.md) | 实现复核第 7 轮：not sound；P0/P1 已修复 |
| [`reviews/2026-12-03-codex-implementation-review-round8.md`](reviews/2026-12-03-codex-implementation-review-round8.md) | 实现复核第 8 轮：not sound；P0/P1 已修复 |
| [`reviews/2026-12-03-codex-implementation-review-round9.md`](reviews/2026-12-03-codex-implementation-review-round9.md) | 实现复核第 9 轮：not sound；P0/P1 已修复 |
| [`reviews/2026-12-03-codex-implementation-review-round10.md`](reviews/2026-12-03-codex-implementation-review-round10.md) | 实现复核第 10 轮：not sound；P0/P1 已修复 |
| [`reviews/2026-12-03-codex-implementation-review-round11.md`](reviews/2026-12-03-codex-implementation-review-round11.md) | 实现复核第 11 轮：所有 host 级 P0 已关闭；仅余 PM 实板 HIL 前置及 P1/P2 |
| [`reviews/2026-12-03-codex-implementation-review-round12.md`](reviews/2026-12-03-codex-implementation-review-round12.md) | 实现复核第 12 轮：PM 文本/阈值原子性通过；FI 0x1600 配置待关闭 |
| [`reviews/2026-12-03-codex-implementation-review-round13.md`](reviews/2026-12-03-codex-implementation-review-round13.md) | 实现复核第 13 轮：无纯软件 P0；FI 六组报文/PM hooks 通过；余 HIL 前置与 P1/P2 |
| [`reviews/2026-12-03-codex-implementation-review-round14.md`](reviews/2026-12-03-codex-implementation-review-round14.md) | 实现复核第 14 轮：条件性 PM 拒绝路径 P0 与 P1 已修复，待最终复核 |
| [`reviews/2026-12-03-codex-implementation-review-round15.md`](reviews/2026-12-03-codex-implementation-review-round15.md) | 实现复核第 15 轮：无纯软件 P0，可进入实板 HIL；AM I/O 错误分类 P1 已修复 |
| [`reviews/2026-12-03-codex-implementation-review-round16.md`](reviews/2026-12-03-codex-implementation-review-round16.md) | 实现复核第 16 轮：复核中发现并关闭 PM 失联 ON 越权 P0；余 8 项 P1/4 项 P2，继续闭环 |
| [`reviews/2026-12-03-codex-implementation-review-round17.md`](reviews/2026-12-03-codex-implementation-review-round17.md) | 实现复核第 17 轮：新 pm_board 发现 3 项电源保护 P0（EXTI 极性、ON 边沿窗口、DMA 逐帧漏检），已修复 |
| [`reviews/2026-12-03-codex-implementation-review-round18.md`](reviews/2026-12-03-codex-implementation-review-round18.md) | 实现复核第 18 轮：ADC 锁存/看门狗回绕通过；发现 ON 屏蔽窗口，已用短路口电平复核关闭；评审被供应商内容过滤中断 |
| [`reviews/2026-12-03-codex-implementation-review-round19.md`](reviews/2026-12-03-codex-implementation-review-round19.md) | 实现复核第 19 轮（全新会话）：发现持续低电平先拉高、DMA ISR 同步串口两项 P0；已加写前拒绝与日志环形队列，并完成 AM 三副本保存事务、FI 双提交副本、A5 USART6 |
| [`reviews/2026-12-03-codex-implementation-review-round20.md`](reviews/2026-12-03-codex-implementation-review-round20.md) | 实现复核第 20 轮：发现屏蔽后清 pending 仍吞新边沿 P0；已改为事务内绝不清 pending，并修复 0x1805 事件覆盖、AM 备份读失败、TX 超时残留分片 |
| [`reviews/2026-12-03-codex-implementation-review-round21.md`](reviews/2026-12-03-codex-implementation-review-round21.md) | 实现复核第 21 轮：发现 ADC EXTSEL=9（TIM4_CC4）而非 TIM2_TRGO=6 的 P0；已修正为 0x16000300 |
| [`reviews/2026-12-03-codex-implementation-review-round22.md`](reviews/2026-12-03-codex-implementation-review-round22.md) | 实现复核第 22 轮：确认 ADC 触发源修复；因复核期间编辑导致 host 构建短暂失败并交回 |
| [`reviews/2026-12-03-codex-implementation-review-round23.md`](reviews/2026-12-03-codex-implementation-review-round23.md) | 最终复核：无纯软件 P0；host 31/31、ASan/UBSan 31/31、五 ARM 目标、strict PASS；余 P1 为 HIL 测量与 FI 边界项 |
| [`reviews/2026-12-03-codex-implementation-review-round24.md`](reviews/2026-12-03-codex-implementation-review-round24.md) | 第 23 轮后两处改动复核：无 P0；FI 半字补齐与 A5 分流重同步通过 |
| [`reviews/2026-12-03-codex-implementation-review-round25.md`](reviews/2026-12-03-codex-implementation-review-round25.md) | AM 真实 F3 适配复核：发现 ADC DMA 请求/ADC4 引脚与三板 CAN SLEEP 两类 P0，已修正 |
| [`reviews/2026-12-03-codex-implementation-review-round26.md`](reviews/2026-12-03-codex-implementation-review-round26.md) | 第 26 轮：确认 P0 修复；AM 去掉不存在的 DMA CSELR、清 SYSCFG ADC24 重映射、ISR 只清 TC/TE、CAN 载荷直接流入解析器 |
| [`reviews/2026-12-03-codex-implementation-review-round27.md`](reviews/2026-12-03-codex-implementation-review-round27.md) | 第 27 轮：无纯软件 P0；AM CAN 改为直接流式解析；修正协议 RX ID 为参考过滤器 ID |
| [`reviews/2026-12-03-codex-implementation-review-round28.md`](reviews/2026-12-03-codex-implementation-review-round28.md) | 第 28 轮：发现 AM 用滤波器高半字编码比较 11 位 ID 的 P0；已改为 0x140+type/0x250/0x240+type |
| [`reviews/2026-12-03-codex-implementation-review-round29.md`](reviews/2026-12-03-codex-implementation-review-round29.md) | 第 29 轮：无纯软件 P0；AM 11 位收发 ID 修复通过；新增 RX 跨 ID 复位与 20 ms 截断超时 |
| [`reviews/2026-12-03-codex-implementation-review-round30.md`](reviews/2026-12-03-codex-implementation-review-round30.md) | 第 30 轮最终复核：无纯软件 P0；host/ASan 31/31、六 ARM、strict PASS；余 P1/P2 为实板测量与边界项 |
| [`reviews/2026-12-03-codex-implementation-review-round31.md`](reviews/2026-12-03-codex-implementation-review-round31.md) | 第 31 轮：无纯软件 P0；确认四个 FI 提交副本；指出 FI 上报饥饿、PM A5 内层未复位、AM 计数口径问题，均已修正 |
| [`reviews/2026-12-03-codex-implementation-review-round32.md`](reviews/2026-12-03-codex-implementation-review-round32.md) | 第 32 轮：无纯软件 P0；FI 环形队列公平性、PM A5 双层复位、AM 诊断计数通过；补入发送侧丢帧 |
| [`reviews/2026-12-03-codex-implementation-review-round33.md`](reviews/2026-12-03-codex-implementation-review-round33.md) | 第 33 轮：无纯软件 P0；AM 发送侧丢帧并入汇总；修正一次应答丢失被计两次的问题 |
| [`reviews/2026-12-03-codex-implementation-review-round34.md`](reviews/2026-12-03-codex-implementation-review-round34.md) | 第 34 轮：无纯软件 P0；单次计数修复通过；余项均为硬件时序/HIL 或有界物理边界 |
| [`reviews/2026-12-03-codex-implementation-review-round35.md`](reviews/2026-12-03-codex-implementation-review-round35.md) | 第 35 轮：无纯软件 P0、无登记入口缺失；FI 格式标记通过；真实 HAL/协作调度状态确认；余项为 HIL 与物理边界 |
| [`reviews/2026-12-03-codex-implementation-review-round36.md`](reviews/2026-12-03-codex-implementation-review-round36.md) | 第 36 轮：无纯软件 P0；独立重算 AM 栈预算为 2,016 B / 余量 864 B；其余为 HIL 与有界物理边界 |
| [`reviews/2026-12-03-codex-implementation-review-round37.md`](reviews/2026-12-03-codex-implementation-review-round37.md) | 第 37 轮：发现 AM 启动未接 boot 自检、ADC 自采样与 UID 上报三项，已接入并加测；栈预算按新链重算 |
| [`reviews/2026-12-03-codex-implementation-review-round38.md`](reviews/2026-12-03-codex-implementation-review-round38.md) | 第 38 轮：确认启动接入；指出半回调可提前通过自检、UID 无重试、采样入口参数回归，均已修正 |
| [`reviews/2026-12-03-codex-implementation-review-round39.md`](reviews/2026-12-03-codex-implementation-review-round39.md) | 第 39 轮：无纯软件 P0；指出四路 DMA 完成位未配对与 boot 诊断误报，已修正；栈预算 2,016 B |
| [`reviews/2026-12-03-codex-implementation-review-round40.md`](reviews/2026-12-03-codex-implementation-review-round40.md) | 第 40 轮：无纯软件 P0；指出 2/3 提前完成后仍可跨窗拼接，已加半窗后 2/3 双完成判定 |
| [`reviews/2026-12-03-codex-implementation-review-round41.md`](reviews/2026-12-03-codex-implementation-review-round41.md) | 第 41 轮：无纯软件 P0；确认 2→0→1→3 修复；余项为四路独立 DMA 的硬件批次一致性与 HIL |
| [`reviews/2026-12-03-codex-implementation-review-round42.md`](reviews/2026-12-03-codex-implementation-review-round42.md) | 第 42 轮：发现 AM 启动遥测/LED/错误路径未接、AM RX0 业务 ID 与 SCE 行为、0x2F/0x101B/0x1103 兼容性、PM 通信自检未推进、FI 槽位无超时回收 |
| [`reviews/2026-12-03-codex-implementation-review-round43.md`](reviews/2026-12-03-codex-implementation-review-round43.md) | 第 43 轮：确认大批修复；指出 LED 溢出误判、遥测寻址、UID 门控重置、SCE 多发 0x150、PM 仅比长度，均已修正 |
| [`reviews/2026-12-03-codex-implementation-review-round44.md`](reviews/2026-12-03-codex-implementation-review-round44.md) | 第 44 轮：确认五项修复；余 0x1500 周期状态、原始标志消费者、0x1100 指针语义；已补 0x1500 |
| [`reviews/2026-12-03-codex-implementation-review-round45.md`](reviews/2026-12-03-codex-implementation-review-round45.md) | 第 45 轮：0x1500 已入镜像；指出目的地址、状态来源与环满跳周期，已改 1/0、环满重试并加断言 |
| [`reviews/2026-12-03-codex-implementation-review-round46.md`](reviews/2026-12-03-codex-implementation-review-round46.md) | 第 46 轮：无纯软件 P0；0x1500 寻址/重试通过；余项为不可恢复的参考运行态语义与 HIL |
| [`reviews/2026-12-03-codex-implementation-review-round47.md`](reviews/2026-12-03-codex-implementation-review-round47.md) | 第 47 轮：发现 0x2C 日志缓冲越界 P0；补 0x1014/0x1019/自动寻址；0x2C 饱和与 8 位组号已修正 |
| [`reviews/2026-12-03-codex-implementation-review-round48.md`](reviews/2026-12-03-codex-implementation-review-round48.md) | 第 48 轮：确认 P0 修复；指出自动寻址复用自检结果、换组 TX 旧 ID、滤波失败未回传，均已修正 |
| [`reviews/2026-12-03-codex-implementation-review-round49.md`](reviews/2026-12-03-codex-implementation-review-round49.md) | 第 49 轮：确认寻址重启/换组重绑；指出 100ms 抑制语义、完成保存/复位与主循环顺序，已修正 |
| [`reviews/2026-12-03-codex-implementation-review-round50.md`](reviews/2026-12-03-codex-implementation-review-round50.md) | 第 50 轮：确认保存/复位路径；指出重试期间组号可变、完成帧 BUSY 丢失、drain 中换组，均已修正 |
| [`reviews/2026-12-03-codex-implementation-review-round51.md`](reviews/2026-12-03-codex-implementation-review-round51.md) | 第 51 轮：确认组冻结/撤回/两帧重试；指出通知重试重复写 Flash、100ms 上限、二次 0xFF，均已修正 |
| [`reviews/2026-12-03-codex-implementation-review-round52.md`](reviews/2026-12-03-codex-implementation-review-round52.md) | 第 52 轮：无纯软件 P0；三处修复确认；补参考 100 tick 通知等待后再复位 |
| [`reviews/2026-12-03-codex-implementation-review-round53.md`](reviews/2026-12-03-codex-implementation-review-round53.md) | 第 53 轮：无纯软件 P0；指出 100ms 起点偏早、零时刻哨兵、无 can_send 默认成功，均已修正 |
| [`reviews/2026-12-03-codex-implementation-review-round54.md`](reviews/2026-12-03-codex-implementation-review-round54.md) | 第 54 轮：无纯软件 P0；计时三处修复确认；补 HAL 无 now_ms 时的 poll 时间回退 |
| [`reviews/2026-12-03-codex-implementation-review-round55.md`](reviews/2026-12-03-codex-implementation-review-round55.md) | 第 55 轮（新会话）：无纯软件 P0；发现通知等待期非 0xFF 的 0x1005 可提前复位，已改为寻址期间忽略所有 0x1005 |

## 相关输入

- `reports/{AM,FI,PM}_report.md`、`reports/FINAL_report.md`：模块画像、协议、业务链、命令接口。
- `reports/{AM,FI,PM}_verification.md`：对抗式复核与残留风险。
- `shared/45_FINAL_CLASSIFICATION.tsv`：1349 行逐函数分类（补丁后）。
- `shared/20_PROTOCOL_SHARED.md`：三模块协议底账（B 帧 cmd 偏移以报告修正为准）。
- `project/`：当前反编译参考构建（host oracle，12/12 测试通过）。

## 当前状态

实现已进入 host 可执行阶段，并在 2026-12-03 完成三十轮 Codex 只读复核和修复循环。第 17–30 轮在 `pm_board`/`am_board` 真实 F4/F3 适配器上依次关闭了：短路输入极性、ON 边沿窗口、DMA 逐帧漏检、持续低电平先拉高、ISR 同步串口、ADC EXTSEL 触发源、F303 DMA 请求映射/ADC4 引脚、三板 CAN SLEEP、AM 过滤器 ID 比较等 P0；第 30 轮最终复核无纯软件 P0，可进入真实 HAL 接线与限流空载 HIL：
- 已修正 P0：FI 20B 本地 RX 描述符（非线上头）、AM 用户页 `0xE0` 字节、PM `power_auto` `0x25` 字节、AM/FI/PM 应用 Flash 窗口（100/16/128 KiB），以及 PM 保护/看门狗/安全电平、公共 TX 非法模式、FI 板级初始化等实现项。
- 第 15 轮后已关闭：AM I/O 错误分类、公共 TX 分片/丢失完成回收、AM DMA 同批 seqlock、FI 半写描述页、FI 双卡逐槽读写、AM 旧页保存失败一致性、PM 调试 FIFO 消费者、PM INT32_MIN、FI 注册长度。
- 当前证据：host 31/31、ASan/UBSan 31/31、ARM 六个目标链接成功（`am_board` 真实 F3、`fi_board` 真实 F0、`pm_board` 真实 F4；ADC/EXTI/CAN/USART 向量均为强 handler）；`tools/check_coverage.py --strict` 已 PASS：0 条通配符、0 条显式缺口、657 条重实现行、72 条命令长度齐全，并有空测试/符号删除/注册域变更的负向变异自检。
- 最终 Codex 复核（第 30 轮）结论：**无纯软件 P0**；host 31/31、ASan/UBSan 31/31、六个 ARM 目标、`--strict` PASS。剩余 P1/P2 为 AM CAN 掩码/列表与 DMA 批次、FI 迟到中止/双卡公平/三标记全失、PM Flash 追加屏蔽期时限、AM HardFault/丢帧计数、PM 截断 A5 超时。
- 未签收边界：PM 实板限流空载保护放行（HSE/短路极性/采样点假设、2 ms ADC 帧间隔、关断引脚电平时延、Flash 擦除期间保护响应）、FI CAN 邮箱/掉电/双卡射频、AM 真实 DMA 时序与 CAN 互通。`am_board` 已提供真实 F3 适配器，但仍需实板验证 ADC 引脚/DMA 映射与栈余量。
