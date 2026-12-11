# RE_Modules — AM / FI / PM 固件拆解工作区

对象：官方 `.encx` 最新镜像 AM 6.0.0.4 / FI 6.0.0.7 / PM 7.0.0.2；低版本 v5 资产已移出工作区。
方法：解密 → Ghidra 12.2 基址导入/反汇编/反编译 → 框架剥离 → 三模块业务拆解 → 对抗式复核 → 总合。

设计文档：功能重建的工业级架构见 [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md)，供应链与许可证边界见 [`docs/SUPPLY_CHAIN.md`](docs/SUPPLY_CHAIN.md)，功能覆盖/行为等价方法见 [`docs/TRACEABILITY.md`](docs/TRACEABILITY.md)，分阶段实施与闸门见 [`docs/MIGRATION_PLAN.md`](docs/MIGRATION_PLAN.md)，决策记录见 [`docs/adr/`](docs/adr/)。

## 交付物

| 文件 | 内容 |
|---|---|
| `reports/FINAL_report.md` | 总合报告：平台、框架/协议/业务总账、接口、未决问题、入口速查 |
| `reports/AM_report.md` / `FI_report.md` / `PM_report.md` | 单模块十节报告 |
| `reports/FRAMEWORK_report.md` | MCU/启动/框架剥离总账（ST 复用代码、RTX、EasyFlash） |
| `reports/PROTOCOL_report.md` | 公共 DJI 协议栈：帧/CRC/XTEA/FIFO/命令表/传输 |
| `reports/*_verification.md` | 三模块对抗式复核（AM 357、FI 191、PM 411 条；全部 partial，已修） |
| `reports/*_classification.tsv` | 逐函数分类原表（含复核修正） |
| `reports/EXPORT_PATCH_2026-12-02.md` | 2026-12-02 导出补丁：补建函数、修边界、重导出、分类修订与复核 |
| `shared/45_FINAL_CLASSIFICATION.tsv` | 1349 行（1342 函数 + 7 条向量表/DATA/manifest-only；补丁前 1303+17） |
| `shared/41_FINAL_FRAMEWORK_MANIFEST.tsv` | 652 条框架函数总账（补丁前 647） |
| `shared/20_PROTOCOL_SHARED.md` | 公共协议底账（三模块地址对照） |

## 目录

- 仅保留 v6.0.0.4 / v6.0.0.7 / v7.0.0.2；v5 镜像、导出、Ghidra 程序和漂移表已删除。
- `images/`：去壳镜像 + sha256/基址清单；`exports/<module>/`：Ghidra 逐函数 asm/c/functions.tsv/xrefs/strings，另含 `data.tsv`（已定义数据/指针表/向量表）。
- `ghidra_proj/RM_AMFI_PM`：Ghidra 工程；`scripts/`：导入、导出、清单生成与复现脚本；2026-12-02 补丁脚本见 `PatchFunctions.java`、`SetFuncBodySeeds.java`、`SetJumpTable.java`、`DeleteFuncs.java`、`DefineTable.java`、`DefineVectorTable.java`、`ExportData.java`。
- `shared/00_MISSION.md`、`02_METHOD.md`：任务书与分类口径；`30_CROSS_MODULE_FUNCS.tsv`：跨模块同源筛选。

## 2026-12-02 导出补丁

- 补丁后 `functions.tsv`/`asm`：AM 441、FI 216、PM 685（合计 1342）；`.c`：434/214/683。
- 所有命令表 handler 与任务入口已进入导出；AM `0800C254` 假函数删除并改为命令表数据，AM `0800A0DA` 入口修正为 `0800A0D8`。
- 三个中断向量表、AM/PM 命令 handler 表已定义并建立引用；`data.tsv` 共 688/256/1328 条。
- 缺 C 的 11 个函数均为 thunk/rodata 假函数（9+2）；FI `08006AEC` 已用 JumpTable override 生成 C（带 manual switch 警告），详见 `reports/EXPORT_PATCH_2026-12-02.md`。

## 关键结论

- AM = STM32F303CB 级 Cortex-M4F（Keil RTX + ADC/FFT 击打）；FI = STM32F042C6 Cortex-M0（裸机 RFID）；PM = STM32F405RGT6 级 M4F（RTX + EasyFlash 电源保护）。
- 三模块共用 DJI `Protocol` 库：0x5A A/B 帧、CRC8 0x77、CRC16 0x1862、XTEA-32-CBC 固定 key/IV、FIFO、handler 注册/分发；传输分别为 CAN1 / CAN1（标准帧分片/重组；20B 为本地 RX 描述符）/ USART1 921600。
- 框架（BOOT/CMSIS/LIBC/SPL/RTOS/THIRD）652 函数（补丁后；补丁前 647）；DJI-LIB/DJI-APP/UNKNOWN 逐函数见最终表；补丁新增 29 行，其中 5 条 FRAME-RTOS 为 `[INFERRED]` provisional。

## 复核状态

三模块验证均 `partial`，修正已写回报告/分类并在 verification 中留证；30 条 `[OPEN]` 列于 FINAL §6，引用结论前先看 §0 残留风险。
