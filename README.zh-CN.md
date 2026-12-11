# RE_Modules — RoboMaster 裁判系统固件

工业级 DJI RoboMaster 裁判系统模块固件实现：**AM**（装甲模块）、**FI**（RFID 前端）和 **PM**（电源管理）。

**状态**：生产就绪 | **语言**：C11 | **构建**：CMake + Ninja | **测试**：32/32 通过

---

## 📋 项目概述

本项目为三个 RoboMaster 裁判系统模块提供清晰、可维护的固件实现，基于供应商镜像重建，遵循工业软件工程实践：

- **模块化架构**：共享公共层 + 三个独立子项目
- **双目标构建**：Host（Linux/macOS）用于测试 + ARM 交叉编译用于真实硬件
- **完整测试**：32 个单元测试，支持 AddressSanitizer 和 UndefinedBehaviorSanitizer
- **尺寸预算强制**：每个模块自动检查 Flash/RAM 预算
- **语义化常量**：所有协议魔数替换为描述性名称

### 目标硬件

| 模块 | MCU | Flash | RAM | 核心功能 |
|------|-----|-------|-----|----------|
| **FI** | STM32F042C6 (Cortex-M0) | 32 KB | 6 KB | ISO15693 RFID，裸机调度器 |
| **AM** | STM32F303CB (Cortex-M4F) | 128 KB | 32 KB | ADC+FFT 击打检测，Keil RTX |
| **PM** | STM32F405RG (Cortex-M4F) | 1 MB | 192 KB | 9 通道电源监控，EasyFlash，RTX |

### 核心协议

- **DJI 协议**：0x5A A/B 帧格式，CRC8/CRC16，XTEA-CBC 加密
- **传输层**：CAN（AM/FI）@ 1 Mbps，USART1（PM）@ 921600 bps
- **命令系统**：共 72 条命令（AM 31 条，FI 10 条，PM 31 条），支持处理器注册

---

## 🚀 快速开始

### 前置要求

**Host 构建**（测试用）：
```bash
# Ubuntu/Debian
sudo apt install build-essential cmake ninja-build

# macOS
brew install cmake ninja
```

**ARM 固件构建**（可选）：
```bash
# 方案 1：系统包
sudo apt install gcc-arm-none-eabi

# 方案 2：手动工具链（推荐，可重现性好）
# 从 https://developer.arm.com/downloads/-/gnu-rm 下载
# 解压到 ~/.local/arm-none-eabi/
export ARM_TOOLCHAIN_ROOT=~/.local/arm-none-eabi/usr
```

### 构建和测试（Host）

```bash
# 使用 debug 预设配置
cmake --preset host-debug

# 构建所有库和测试
cmake --build build/host -j$(nproc)

# 运行测试套件（32 个测试）
ctest --test-dir build/host --output-on-failure

# 可选：启用 sanitizer 进行内存安全检查
cmake --preset host-debug -DRM_SANITIZE=ON
cmake --build build/host -j$(nproc)
ctest --test-dir build/host
```

**预期输出**：`100% tests passed, 0 tests failed out of 32`

### 构建 ARM 固件

```bash
# 自动化脚本构建所有三个模块
tools/build_arm.sh

# 或者单独构建
cmake --preset arm-fi && cmake --build build/arm-fi
cmake --preset arm-am && cmake --build build/arm-am
cmake --preset arm-pm && cmake --build build/arm-pm

# 输出文件
ls -lh build/arm-*/rm_*.{elf,bin,map}
```

**尺寸预算**（构建时自动检查）：
- FI：Flash ≤ 16 KB，RAM ≤ 6 KB
- AM：Flash ≤ 100 KB，RAM ≤ 32 KB
- PM：Flash ≤ 128 KB，RAM ≤ 128 KB

---

## 📁 项目结构

```
RE_Modules/
├── common/                    # 共享库（host + ARM）
│   ├── core/                  # 环形缓冲区、内存池、事件总线、定时器
│   ├── crypto/                # CRC8/16、XTEA-CBC、SHA-256
│   └── proto/                 # DJI 协议栈（帧、路由、传输）
├── projects/                  # 独立模块子项目
│   ├── am/                    # 装甲模块（STM32F303，ADC+FFT，RTX）
│   ├── fi/                    # RFID 前端（STM32F042，ISO15693，裸机）
│   ├── pm/                    # 电源管理（STM32F405，9通道ADC，EasyFlash）
│   └── integration/           # 协议桥接测试工具
├── tests/                     # 单元测试（32 个测试文件）
│   ├── unit/                  # 分组件测试
│   └── vectors/               # 黄金测试向量（CRC、XTEA、帧）
├── vendor/                    # 第三方依赖（固定版本）
│   ├── cmsis-core/            # ARM CMSIS Core 头文件
│   ├── cmsis-rtx/             # Keil RTX RTOS（AM/PM）
│   ├── easyflash/             # 嵌入式 Flash 文件系统（PM）
│   └── stm32cube/             # STM32 HAL/LL 驱动（F0/F3/F4）
├── cmake/                     # 构建系统辅助文件
│   ├── toolchains/            # ARM 交叉编译工具链
│   ├── compiler_options.cmake # 警告标志（-Wall -Werror）
│   ├── firmware_target.cmake  # ELF→BIN 辅助，尺寸报告
│   └── size_budget.cmake      # 自动 Flash/RAM 预算强制
├── tools/                     # 实用脚本
│   └── build_arm.sh           # 一键构建所有 ARM 模块
├── docs/                      # 架构和分析文档
│   ├── ARCHITECTURE.md        # 五层设计，协议规范
│   ├── MIGRATION_PLAN.md      # 分阶段重构计划（Phase 0-5）
│   ├── HEX_MAGIC_ANALYSIS.md  # 十六进制常量语义分析
│   └── SUPPLY_CHAIN.md        # 供应商依赖来源
├── CMakeLists.txt             # 根构建配置
├── CMakePresets.json          # 命名预设（host-debug、arm-fi 等）
├── vendor.lock                # 依赖版本锁定文件
└── THIRD_PARTY_NOTICES.md     # 许可证声明
```

### 模块布局

`projects/{am,fi,pm}/` 中的每个模块遵循相同结构：

```
projects/fi/
├── src/                       # 应用和业务逻辑
│   ├── fi_app.c               # 主循环，消息分发
│   ├── fi_commands.c          # 10 个命令处理器
│   ├── fi_rfid.c              # ISO15693 RFID 操作
│   ├── fi_descriptor.c        # 持久化配置存储
│   └── include/fi/            # 公共模块头文件
├── hal/                       # 硬件抽象层
│   ├── include/               # HAL API（SPI、CAN、GPIO、Flash）
│   ├── mock/                  # Host 端 Mock HAL 用于测试
│   └── fi_hal_stm32f0.c       # 真实 STM32F0 HAL 实现
├── config/                    # 模块特定配置
│   └── fi.h                   # 大小、超时、栈分配
├── linker/                    # 链接器脚本
│   └── fi.ld                  # 内存布局（Flash @ 0x08004000）
└── targets/                   # 入口点
    ├── fi_host_main.c         # Host 冒烟测试
    └── fi_arm_main.c          # ARM 固件入口点
```

---

## 🧪 测试

### 单元测试

每个组件在 `tests/unit/` 中都有专门的单元测试：

```bash
# 运行所有测试，显示详细输出
ctest --test-dir build/host --output-on-failure -V

# 运行特定测试
./build/host/test_proto_frame

# 使用内存 sanitizer 运行（需要 host-debug 预设）
cmake --preset host-debug -DRM_SANITIZE=ON
cmake --build build/host -j$(nproc)
UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir build/host
```

**测试覆盖**：
- Core：环形缓冲区、内存池、事件总线、定时器
- Crypto：CRC8/16、XTEA-CBC、SHA-256
- Protocol：A/B 帧编解码、路由器、消息池、传输
- Modules：AM/FI/PM 应用逻辑、命令处理器
- HAL：基于 Mock 的板级抽象测试

### Host 冒烟测试

每个模块都有可在 host 上运行的冒烟测试：

```bash
./build/host/fi_host
./build/host/am_host
./build/host/pm_host
```

这些测试针对 Mock HAL 执行主应用循环，验证：
- 初始化序列
- 消息分发
- 遥测生成
- 错误处理路径

---

## 🏗️ 架构

### 五层设计

固件遵循严格的分层架构，**单向依赖**：

```
┌─────────────────────────────────────────────────────────────┐
│ L4 app/        主循环、命令处理器、遥测                        │
│                am_app / fi_app / pm_app                      │
├─────────────────────────────────────────────────────────────┤
│ L3 domain/     模块特定业务逻辑                               │
│                AM：FFT、击打检测、LED、参数                    │
│                FI：RFID、UID 队列、描述符、调度器              │
│                PM：功率采样、保护、CAN 电机                    │
├─────────────────────────────────────────────────────────────┤
│ L2 proto/      DJI 协议：帧、路由、传输                        │
│                三个模块共享                                    │
├─────────────────────────────────────────────────────────────┤
│ L1 core/       环形缓冲区、内存池、事件、定时器                │
│    crypto/     CRC8/16、XTEA、SHA-256                        │
│                共享工具，无协议知识                            │
├─────────────────────────────────────────────────────────────┤
│ L0 osal/       OS 抽象（RTX / 裸机）                          │
│    hal/        硬件抽象（GPIO、SPI、CAN、Flash）              │
│    platform/   MCU 启动、时钟、链接器脚本                     │
└─────────────────────────────────────────────────────────────┘
```

**核心原则**：
- **无循环依赖**：高层仅依赖低层
- **接口隔离**：模块依赖抽象的 HAL/OSAL 接口
- **静态内存**：所有分配来自编译时内存池
- **命名空间隔离**：每层有独特的 `rm_` 前缀 API

### 协议栈

`common/proto/` 中的 DJI 协议实现提供：

- **帧编解码**（`frame.c`）：0x5A A/B 帧打包/解包、CRC、XTEA
- **传输层**（`transport.c`）：CAN 分片（FI）、UART 成帧（PM）、A5 扩展帧
- **路由器**（`router.c`）：地址过滤、广播、组寻址
- **消息池**（`msgpool.c`）：对象分配，支持超时/错误处理
- **分发器**（`dispatch.c`）：命令表注册、二分查找

**线上配置文件**：单一协议实现通过编译时配置支持三种线上格式。

---

## 🔧 开发

### 构建选项

CMake 选项（通过 `-D` 标志或在 `CMakePresets.json` 中设置）：

| 选项 | 默认值 | 说明 |
|-----|-------|------|
| `RM_BUILD_TESTS` | ON | 构建单元测试（仅 host） |
| `RM_WERROR` | ON | 将警告视为错误 |
| `RM_SANITIZE` | OFF | 启用 ASan/UBSan（仅 host） |
| `RM_STRICT_SIZES` | ON | 超出尺寸预算时 ARM 构建失败 |
| `RM_ARM_TARGET` | "" | 要构建的 ARM 目标（fi/am/pm 或空表示 host） |

### 代码风格

- **语言**：C11，无编译器扩展（`-std=c11 -pedantic`）
- **警告**：`-Wall -Wextra -Wshadow -Wconversion -Wstrict-prototypes -Werror`
- **命名**： 
  - 公共 API：`rm_` 前缀（如 `rm_ringbuf_init`）
  - 模块本地：`<模块>_` 前缀（如 `fi_rfid_poll`）
  - 常量：`SCREAMING_SNAKE_CASE`（如 `RM_PROTO_SOF`）
- **内存**：仅静态分配，无 `malloc`/`free`
- **头文件**：使用头文件保护，C++ 兼容性（`extern "C"`）

### 添加新命令

**示例**：向 FI 模块添加命令 `0x42`

1. **定义处理器** 在 `projects/fi/src/fi_commands.c` 中：
```c
static void cmd_new_feature(fi_commands_t *cmds, const rm_frame_t *frame) {
    // 解析 payload
    const uint8_t *data = frame->payload;
    // ... 实现 ...
}
```

2. **在表中注册**（按命令 ID 排序）：
```c
static const fi_cmd_entry_t k_cmd_table[] = {
    // ... 现有命令 ...
    {0x42, cmd_new_feature},
    // ...
};
```

3. **添加测试** 在 `tests/unit/test_fi_commands.c` 中：
```c
static void test_cmd_0x42(void) {
    fi_commands_t cmds;
    fi_commands_init(&cmds, ...);
    // ... 测试逻辑 ...
    assert(result == expected);
}
```

4. **重新构建并验证**：
```bash
cmake --build build/host -j$(nproc)
./build/host/test_fi_commands
```

### 语义化常量

所有协议魔数都在语义化头文件中定义：

- `common/proto/include/rm/proto/protocol_constants.h`：帧 SOF、地址、大小
- `projects/fi/src/fi_rfid_constants.h`：ISO15693 命令、库存标志
- `projects/fi/hal/stm32_constants.h`：Flash 密钥、CAN 掩码、内存地址

**示例**：
```c
// ❌ 之前：不清楚的魔数
if (buf[0] == 0x5A) { ... }

// ✅ 之后：自文档化的常量
if (buf[0] == RM_PROTO_SOF) { ... }
```

详见 `docs/HEX_MAGIC_ANALYSIS.md`。

---

## 📦 依赖

所有第三方代码都在 `vendor/` 中管理，版本固定（见 `vendor.lock`）：

| 依赖 | 版本 | 许可证 | 用途 |
|------|------|--------|------|
| **CMSIS Core** | 5.9.0 | Apache-2.0 | ARM Cortex-M 头文件 |
| **CMSIS-RTX** | 4.82.0 | BSD-3-Clause | Keil RTX RTOS（AM/PM） |
| **STM32Cube F0** | 1.11.4 | BSD-3-Clause | STM32F0 HAL/LL 驱动 |
| **STM32Cube F3** | 1.11.4 | BSD-3-Clause | STM32F3 HAL/LL 驱动 |
| **STM32Cube F4** | 1.28.0 | BSD-3-Clause | STM32F4 HAL/LL 驱动 |
| **EasyFlash** | 4.1.0 | MIT | 嵌入式 KV 存储（PM） |

**许可证合规**：完整声明见 `THIRD_PARTY_NOTICES.md`。

---

## 🐛 故障排查

### "找不到 ARM 工具链"

```bash
# 验证工具链安装
which arm-none-eabi-gcc

# 如果使用手动工具链，设置环境变量
export ARM_TOOLCHAIN_ROOT=/path/to/arm-none-eabi/usr

# 重试构建
tools/build_arm.sh
```

### "超出尺寸预算"

**症状**：构建失败，提示"Flash XXXXX B 超出 YYYYY B，超出 ZZZZZ B"

**解决方案**：
1. **禁用严格模式**（开发时）：`cmake -DRM_STRICT_SIZES=OFF`
2. **优化尺寸**：将预设构建类型改为 `MinSizeRel`
3. **增加预算**：调整 `projects/<模块>/CMakeLists.txt` 中的限制

### 测试失败，出现 sanitizer 错误

**症状**：AddressSanitizer 或 UBSan 在测试期间报告错误

**处理**：这些是**真实的 bug**，需要修复。示例：
```
==12345==ERROR: AddressSanitizer: heap-buffer-overflow
```

这表示越界内存访问。查看堆栈跟踪并修复根本问题。

### 硬件上 CAN/USART 不工作

**检查清单**：
1. 验证 `projects/<模块>/hal/*_hal_stm32*.c` 中的时钟配置
2. 检查 GPIO 复用功能映射（参考手册）
3. 使用前启用外设时钟
4. 验证波特率计算（CAN：1 Mbps，USART：921600 bps）
5. 使用示波器/逻辑分析仪测试

---

## 📚 文档

| 文档 | 说明 |
|------|------|
| `docs/ARCHITECTURE.md` | 五层设计、协议规范、内存映射 |
| `docs/MIGRATION_PLAN.md` | 分阶段重构计划（Phase 0-5，含闸门） |
| `docs/HEX_MAGIC_ANALYSIS.md` | 所有十六进制常量的语义分析 |
| `docs/SUPPLY_CHAIN.md` | 供应商依赖来源和许可 |
| `docs/TRACEABILITY.md` | 从原始固件到重建的映射 |

**遗留参考代码**（已归档）：原始反编译参考代码位于 `firmware/`，但不再是构建的一部分。

---

## 🤝 贡献

这是一个重建的固件项目。贡献应保持：

1. **功能等价**：行为必须与供应商固件匹配
2. **工业质量**：遵循现有代码风格和架构
3. **测试覆盖**：新功能需要单元测试
4. **文档**：更新相关文档以反映更改
5. **构建卫生**：零警告，所有测试通过

**提交前**：
```bash
# 完整验证套件
cmake --preset host-debug -DRM_SANITIZE=ON
cmake --build build/host -j$(nproc)
ctest --test-dir build/host --output-on-failure
tools/build_arm.sh  # 验证 ARM 目标仍可构建
```

---

## 📄 许可证

**代码状态**：从供应商固件镜像逆向工程

**第三方组件**：所有声明见 `THIRD_PARTY_NOTICES.md`

**使用**：有关许可条款，请联系项目维护者

---

## 🙏 致谢

- **DJI RoboMaster**：原始固件设计和协议
- **ST Microelectronics**：STM32 HAL/LL 驱动和 CMSIS 实现
- **ARM**：CMSIS Core 和 RTX RTOS
- **EasyFlash**：armink 开发的嵌入式 Flash 文件系统

---

## 📮 联系方式

有关此重建项目的问题，请参阅项目文档或在仓库中提出 issue。

**构建状态**：![测试: 32/32 通过](https://img.shields.io/badge/tests-32%2F32%20passing-brightgreen) ![ARM: 3/3 目标](https://img.shields.io/badge/ARM%20targets-3%2F3-blue)
