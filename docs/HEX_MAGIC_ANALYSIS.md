# RE_Modules 十六进制魔数语义分析

## 分析目标
识别代码中所有语义不明确的十六进制常量，推测其含义，并提供语义化重写建议。

## 1. DJI 协议层魔数

### 1.1 帧格式相关
| 十六进制 | 位置 | 推测语义 | 建议命名 |
|---------|------|----------|---------|
| `0x5A` | frame.c, rx.c | DJI 协议帧头标识符 | `RM_PROTO_SOF` (Start Of Frame) |
| `0x2C` | common.h | AM/PM 消息头长度 44字节 | `RM_MSG_HEADER_SIZE_AM_PM` |
| `0x1C` | （推测） | FI 消息头长度 28字节 | `RM_MSG_HEADER_SIZE_FI` |
| `0x200` | wire.c | 最大帧长度 512字节 | `RM_MAX_FRAME_SIZE` |

### 1.2 地址和类型相关
| 十六进制 | 位置 | 推测语义 | 建议命名 |
|---------|------|----------|---------|
| `0xFF` | router.c, fi_commands.c | 广播地址/通配符 | `RM_ADDR_BROADCAST` |
| `0xF8` | frame.c | B帧标志位掩码（保留位[7:3]） | `RM_FRAME_B_FLAGS_MASK` |

### 1.3 位操作掩码
| 十六进制 | 位置 | 推测语义 | 建议命名 |
|---------|------|----------|---------|
| `0x7FF` | fi_hal_stm32f0.c | CAN 标准帧 ID 掩码（11位） | `CAN_STD_ID_MASK` |
| `0xF` | fi_hal_stm32f0.c | EXTI 配置掩码（4位） | `EXTI_CR_MASK` |

---

## 2. RFID 芯片操作（最需要语义化）

### 2.1 操作码
| 十六进制 | 位置 | 推测语义 | 建议命名 |
|---------|------|----------|---------|
| `0x1F` | fi_rfid.c | 寄存器地址掩码（5位地址空间） | `RFID_REG_ADDR_MASK` |
| `0x40` | fi_rfid.c | 读寄存器操作码 | `RFID_CMD_READ_REG` |
| `0x60` | fi_rfid.c | 突发读操作码 | `RFID_CMD_BURST_READ` |
| `0x80` | fi_rfid.c | 命令操作码 | `RFID_CMD_EXECUTE` |
| `0x7F` | fi_rfid.c | 计数值掩码（清除最高位） | `RFID_COUNT_MASK` |

### 2.2 RFID 初始化序列（ISO15693 / NFC 芯片推测）
**轮询序列** (`k_poll_stream`):
```c
{0x8F, 0x91, 0x3D, 0x00, 0x30, 0x06, 0x01, 0x00}
```
推测含义：
- `0x8F` = 命令字节（RFID_CMD_EXECUTE | 0x0F）
- `0x91` = 寄存器地址 0x11（可能是命令寄存器）
- `0x3D` = 命令参数（ISO15693 Inventory命令标志）
  - Bit[6]=0: 单子载波
  - Bit[5]=1: 高数据率
  - Bit[4]=1: Inventory标志
  - Bit[3:2]=11: 时隙数
  - Bit[1]=0: 不带AFI
  - Bit[0]=1: 有子命令
- `0x00` = AFI（所有类型）
- `0x30` = 子命令（Inventory）
- `0x06` = 掩码长度
- `0x01, 0x00` = 掩码值

建议语义化：
```c
#define RFID_INVENTORY_FLAGS_SINGLE_SUBCARRIER  (0 << 6)
#define RFID_INVENTORY_FLAGS_HIGH_DATARATE      (1 << 5)
#define RFID_INVENTORY_FLAGS_INVENTORY_SET      (1 << 4)
#define RFID_INVENTORY_FLAGS_16_SLOTS           (3 << 2)
#define RFID_INVENTORY_FLAGS_NO_AFI             (0 << 1)
#define RFID_INVENTORY_FLAGS_WITH_SUBCMD        (1 << 0)

#define RFID_INVENTORY_FLAGS_DEFAULT \
    (RFID_INVENTORY_FLAGS_SINGLE_SUBCARRIER | \
     RFID_INVENTORY_FLAGS_HIGH_DATARATE | \
     RFID_INVENTORY_FLAGS_INVENTORY_SET | \
     RFID_INVENTORY_FLAGS_16_SLOTS | \
     RFID_INVENTORY_FLAGS_NO_AFI | \
     RFID_INVENTORY_FLAGS_WITH_SUBCMD)  // = 0x3D

static const uint8_t k_poll_stream[] = {
    RFID_CMD_EXECUTE | 0x0F,          // 0x8F: 执行命令
    0x11,                              // 0x91: 命令寄存器地址
    RFID_INVENTORY_FLAGS_DEFAULT,     // 0x3D: Inventory标志
    0x00,                              // AFI = 所有应用族
    0x30,                              // ISO15693 Inventory命令
    0x06,                              // 掩码长度 = 6位
    0x01, 0x00                         // 掩码值
};
```

**初始化序列 1** (line 565-571):
```c
buf[0] = 0x8F;  // 命令执行
buf[1] = 0x91;  // 命令寄存器
buf[2] = 0x3D;  // 标志
buf[4] = 0xC0;  // 推测：写入单块命令
buf[5] = 0x22;  // 块号高字节
buf[6] = 0x23;  // 块号低字节或数据
```

**初始化序列 2** (line 640-646):
```c
buf[0] = 0x8F;
buf[1] = 0x91;
buf[2] = 0x3D;
buf[4] = 0xF0;  // 推测：写入多块命令
buf[5] = 0x62;  // 起始块号
buf[6] = 0x21;  // 块数量
```

推测 `0xC0` vs `0xF0`:
- `0xC0` = Write Single Block (写单块)
- `0xF0` = Write Multiple Blocks (写多块)

建议命名：
```c
#define RFID_CMD_WRITE_SINGLE_BLOCK   0xC0u
#define RFID_CMD_WRITE_MULTIPLE_BLOCKS 0xF0u
```

### 2.3 RFID 寄存器操作
| 十六进制 | 位置 | 推测语义 | 建议命名 |
|---------|------|----------|---------|
| `0x0D` | fi_rfid.c:307 | 寄存器13（可能是TX配置） | `RFID_REG_TX_CONFIG` |
| `0xDF` | fi_rfid.c:307 | OR掩码（设置bit[7:6,4:0]） | `RFID_TX_ENABLE_MASK` |

---

## 3. Flash 和硬件相关

### 3.1 STM32 Flash 操作
| 十六进制 | 位置 | 推测语义 | 建议命名 |
|---------|------|----------|---------|
| `0x400` | fi_hal_stm32f0.c | Flash 页大小 1024字节 | `FLASH_PAGE_SIZE` |
| `0x45670123` | fi_hal_stm32f0.c | Flash 解锁密钥1（STM32标准） | `FLASH_KEY1` |
| `0xCDEF89AB` | fi_hal_stm32f0.c | Flash 解锁密钥2（STM32标准） | `FLASH_KEY2` |
| `0x20000000` | fi_hal_stm32f0.c | SRAM 基址（Cortex-M） | `SRAM_BASE_ADDR` |
| `0x30` | fi_hal_stm32f0.c | 复制大小 48字（192字节） | `VECTOR_COPY_SIZE_WORDS` |

### 3.2 CAN 相关
| 十六进制 | 位置 | 推测语义 | 建议命名 |
|---------|------|----------|---------|
| `0x7FF` | fi_hal_stm32f0.c | CAN 标准帧 ID 掩码 | `CAN_STD_ID_MASK` |
| 21位移位 | fi_hal_stm32f0.c | CAN TIR 寄存器 ID 位位置 | `CAN_TI0R_STID_POS` |

---

## 4. FI 描述符和配置

### 4.1 描述符偏移
| 十六进制 | 位置 | 推测语义 | 建议命名 |
|---------|------|----------|---------|
| `0x33` | fi_descriptor.c | 提交1偏移 51字节 | `FI_DESC_COMMIT1_OFFSET` |
| `0x56` | fi_descriptor.c | 提交2偏移 86字节 | `FI_DESC_COMMIT2_OFFSET` |
| `0x80` | fi_descriptor.c | 提交3偏移 128字节 | `FI_DESC_COMMIT3_OFFSET` |
| `0xB0` | fi_descriptor.c | 提交4偏移 176字节 | `FI_DESC_COMMIT4_OFFSET` |
| `0x31434946` | fi_descriptor.c | "FIC1" 魔数（little endian） | `FI_DESC_MAGIC` |

### 4.2 FI 序列相关
| 十六进制 | 位置 | 推测语义 | 建议命名 |
|---------|------|----------|---------|
| `0x80` | fi_seq.c | 序列类型标识1 | `FI_SEQ_TYPE_A` |
| `0x81` | fi_seq.c | 序列类型标识2 | `FI_SEQ_TYPE_B` |
| `0xFF` | fi_seq.c | 序列类型默认 | `FI_SEQ_TYPE_DEFAULT` |

---

## 5. 加密和校验（标准算法常量 - 不建议修改）

这些是标准密码学算法的常量，有明确的数学意义：

### 5.1 CRC 多项式
- `0x8C` - CRC8 反射多项式
- `0x8408` - CRC16 反射多项式（即 0x1021 反射后）

### 5.2 XTEA
- `0x9E3779B9` - XTEA delta（黄金分割常数 φ · 2^32）

### 5.3 SHA256
- K 常量数组：SHA256 标准定义的64个32位常量

---

## 6. 重写优先级

### 高优先级（严重影响可读性）：
1. ✅ **RFID 操作序列**：`0x8F, 0x91, 0x3D, 0xC0, 0xF0` 等
2. ✅ **协议魔数**：`0x5A, 0x2C, 0xFF, 0xF8`
3. ✅ **Flash 操作**：`0x45670123, 0xCDEF89AB`

### 中优先级（影响维护性）：
4. ✅ **FI 描述符偏移**：`0x33, 0x56, 0x80, 0xB0`
5. ✅ **位掩码**：`0x7F, 0x1F, 0xDF, 0xF8`

### 低优先级（已有部分语义）：
6. ⚠️ **CAN/硬件地址**：`0x7FF, 0x20000000`

### 不建议修改：
7. ❌ **标准算法常量**：CRC多项式、XTEA delta、SHA256 K数组

---

## 7. 重写原则

1. **使用描述性宏定义**：`#define RFID_CMD_READ_REG 0x40u`
2. **使用枚举**：相关常量组成枚举类型
3. **使用位操作宏**：复杂的位操作应该有清晰的宏
4. **保留注释**：说明推测来源和参考文档
5. **保持等价性**：编译后的二进制代码完全相同
6. **添加单元**：在注释中说明单位（字节、位、毫秒等）

---

## 8. 参考资料

- ISO/IEC 15693: 非接触式智能卡标准
- STM32F0xx 参考手册：Flash、CAN 寄存器定义
- DJI RoboMaster 协议文档（逆向分析结果）
- XTEA 加密算法标准

---

## 9. 本轮语义化落地记录（AM/PM 命令与帧语义）

以下推断已直接改写进源码（纯宏重命名 + 可证明等价的字面量替换），
host 构建 33/33 测试通过，arm-am/arm-pm Flash/RAM 占用与改动前逐字节一致。

### 9.1 AM 命令 ID（am_commands.h 新增 AM_CMD_*）
| ID | 语义 | 依据 |
|----|------|------|
| 0x0004/05/06 | 设置机器人类型/id、配置字(持久/实时) | 处理函数行为 |
| 0x002B/2E | LED 通道命令 / 模块分组色 | am_led 处理 |
| 0x002F | ASCII 状态文本(bullent/glof/collision/bias) | 格式化输出 |
| 0x0031/32 | 攻击参数写入/回报(回复带 0x33) | 参数记录 |
| 0x0080/81/85 | 设备信息(短/全)/状态 | 回复布局 |
| 0x0100 | 回环转发(原样回显) | 处理函数 |
| 0x1005 | 设置分组(0xFF=自动编址) | 校准循环 |
| 0x1007/09/12/13 | 峰值谱/缩放值/ADC 标定/原始值 | 回复布局 |
| 0x1010/11 | UID 读取/匹配(13字节) | UID 处理 |
| 0x1015/16/17/18 | 上报目标/清除装甲状态/击打阈值/阈值回报 | 参数 |
| 0x101A/1B | LED 配置写入/回报(0x30字节) | 参数记录 |
| 0x1100/03 | 错误上报调度/邮箱(4字节) | 遥测 |
| 0x1500/06 | 地址指派/复位(0x1500 双向:AM 上行状态心跳) | 处理函数 |
| 0x1000/14/19 | (仅发送)攻击事件报告/ADC 均值/1s 状态 | am_app 轮询 |

### 9.2 帧与打包语义
| 常量 | 值 | 语义 |
|------|----|------|
| `RM_FRAME_FLAG_XTEA` | 0x02 | B 帧 flag bit1:内容 XTEA 加密(与 FI_REPORT_FLAGS_XTEA 一致,解密器以 (flags&7)==2 判断) |
| `RM_ADDR_TYPE_ARMOR` | 0x02 | 地址类型字节:装甲模块 |
| `AM_CAN_ID_CALIB_NOTIFY` | 0x250 | 自动编址校准的每步握手 CAN 事件 |
| `AM_UID_CAN_ID_FIELD_MASK/SHIFT` | 0x7FF/18 | 扩展 CAN ID 打包:(base+type)&0x7FF<<18 |
| `AM_LED_FRAME_DATA_SIZE` | 0x103 | LED 突发数据帧:3字节头+128×i16 增量 |
| `AM_LED_FRAME_HDR_W0/W8` | 0x0400/0x02000700 | LED 起止帧固定头字(语义不透明,按偏移命名) |
| `AM_RX_TYPE_*` | 0x83/80/82 | LED 帧/错误报告/错误日志的参考接收端类型 |
| `AM_CMD_ATTACK_PARAMS_REPLY` | 0x0033 | 0x32 攻击参数回报的回复 ID |

### 9.3 PM 侧
| 常量 | 值 | 语义 |
|------|----|------|
| `PM_CMD_CHEAKIN_REPLY` | 0x0033 | 0x32 签到读取的回复 ID |
| `PM_CMD_DEBUG_1..8` | 0xE1,E3,E5,E7,E9,EB,ED,EF | 调试命令范围(奇数步进 2) |
| `PM_A5_SOF` | 0xA5 | A5 扩展帧分隔字节 |
| `PM_A5_ID_CAN_FEEDBACK` | 0x0202 | A5 子 ID:电机 CAN 反馈转发 |
| `PM_SHELL_INPUT_BUF` / `PM_SHELL_KEY_DEL` | 0x3F / 0x7F | 密码提示缓冲 / DEL 编辑键 |
| `PM_AUTOTEST_MAX_LENGTH/TIMES` | 0x200 / 0x1E | 通信自检帧长上限(协议最大值)/轮数上限 |

### 9.4 通用哨兵
- `0xFFFF` 哨兵(无效 CRC、漂移计数饱和)统一改为 `UINT16_MAX`。
- `0x80000000/0x7FFFFFFF`(有符号解析界)改为 `INT32_MIN/INT32_MAX`。
