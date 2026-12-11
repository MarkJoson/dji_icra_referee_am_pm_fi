# ADR-0002：一套协议栈 + 三套 wire profile

- 状态：提议（2026-12-03）
- 关联：`docs/ARCHITECTURE.md` §5.3

## 背景

AM/FI/PM 共用同一套 DJI Protocol 库，但存在差异：

- 传输：AM/FI 是 CAN1 经典帧；PM 是 USART1 921600。
- FI 的 CAN 传输：发送按最多 8 数据字节/帧分片；接收把 CAN ID、帧标志、DLC、数据组装成 **20B 本地 RX 描述符**（`+0` 目的 ID、`+0xA` DLC、`+0xB` 数据），再由传输层按 ID 重组为 `0x5A` 字节流。**20B 不是线上私有头**。
- PM 的 A 型帧 robot/receiver/sender/cmd 整体 -1；另有 `0xA5` CAN 扩展帧（CRC8 0xFF/CRC16 0xFFFF）。
- B 型帧三模块偏移一致（cmd@0xD-E、seq@0xA-B）。
- 命令表、池头（0x2C vs 0x1C）、超时/错误码有差异。

## 决策

1. 只实现**一套** `frame_codec`、`router`、`pool`、`dispatch`、`tx`。
2. 差异用 `const rm_wire_profile_t` 描述（字段偏移、最大长度、A5 扩展）；三套 profile 常量：`rm_wire_am`、`rm_wire_fi`、`rm_wire_pm`。**wire profile 不含任何线上私有头字段**。
3. 传输差异用 `rm_transport_ops_t` 抽象；FI 的 CAN 分片/重组与 20B 本地 RX 描述符在 CAN transport 内处理；PM A5 作为独立子模块，不污染 A/B codec。
4. 禁止 `#ifdef AM/FI/PM` 出现在 codec 内部；模块差异只能通过 config/profile 注入。
5. 三套 profile 在 host 上都被测试；差分/向量必须覆盖全部 profile。FI 的 golden 向量必须包含真实 CAN ID、DLC、数据与重组结果。

## 理由

- 避免三份复制导致的修复遗漏；
- 新模块/新传输只需新增 profile/transport；
- host 上可同时编译三 profile，测试成本低。

## 后果

- profile 字段偏移必须与报告逐项核对，错误会同时影响三模块；
- `frame_codec` 需要做偏移范围/长度校验，防止 profile 配置错误导致越界；
- PM 的 A5 扩展与 A/B 帧共享 pool/dispatch，但 CRC/字段布局独立；
- FI 是字节流分片，重组必须处理同一 ID 的连续帧、丢帧/乱序/超时；不能假设单帧即完整协议帧；
- 测试矩阵从 1 套变为 3 套，CI 时间增加，但可并行。
