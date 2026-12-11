# ADR-0003：OSAL 双后端（RTX / 裸机）

- 状态：提议（2026-12-03）
- 关联：`docs/ARCHITECTURE.md` §5.2、`docs/SUPPLY_CHAIN.md` SC-03

## 背景

- AM：Keil RTX4；taskinit / Attack_Detect / EffectLed / proto rx/tx。
- PM：Keil RTX4；START + 8 个任务（FLASH_OP、INTERFACE、INTERFACE_SEND、INTERFACE_EXT、POWER、DEBUG、EXTCAN_FORWARD、AUTOTEST）。
- FI：裸机；TIM2 1ms 协议 tick、TIM3 1ms 软定时器、主循环 10/100/500ms。
- 三模块业务代码希望复用同一套 domain/proto；不能把 RTX 调用散落到业务层。

## 决策

1. 定义 `rm_osal` API：task、mutex、sem、queue、tick、delay、critical。
2. **AM/PM 后端**：优先映射 CMSIS_5 中的 **RTX4**（与原厂同源），保留原任务优先级、栈大小、周期；RTX5/CMSIS-RTOS2 作为验证通过后的可选升级。
3. **FI 后端**：裸机协作式工作项 + 软定时器 + ISR 安全队列；不引入 RTOS。
4. 业务/domain/proto 层只调用 `rm_osal`，禁止直接 include RTX/CMSIS-RTOS 头。
5. ISR 只清标志/读写队列/投递事件；禁止阻塞、打印、长循环。
6. 锁顺序固定：`proto` → `domain` → `event` → `hal/param`；持锁禁止回调未知订阅者。

## 理由

- 保持三模块业务代码同构，降低维护成本；
- RTX4 与原厂同源，优先保证调度/时序等价；RTX5 作为维护升级路径；
- FI 保持裸机简单性；
- host 上提供 pthread/协作式后端，支持 SIL 与差分。

## 后果

- 需要一个薄适配层；RTX4/RTX5 的 API/时序差异需验证；
- FI 的“任务”是周期工作项，不能使用阻塞等待；domain 代码需避免依赖“任务永久阻塞”语义；
- 任务栈/优先级集中配置，size/栈水位必须报告；
- OSAL API 需要覆盖邮箱/事件标志的等价语义，避免业务层直接调用 RTX mailbox。
