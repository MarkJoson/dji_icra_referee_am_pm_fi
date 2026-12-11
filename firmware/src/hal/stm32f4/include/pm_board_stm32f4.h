#ifndef PM_BOARD_STM32F4_H
#define PM_BOARD_STM32F4_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pm/pm_hal.h"
#include "rm/proto/frame.h"

#ifdef __cplusplus
extern "C" {
#endif

struct pm_app;

/*
 * PM board adapter for the STM32F405RGT6 reference layout.
 *
 * Peripherals owned by this adapter (see reports/PM_report.md 1.2/6):
 *   - HSE 8 MHz -> PLL 168 MHz, APB1 42 MHz, APB2 84 MHz, SysTick 1 ms.
 *   - PB0/PB1/PB2 chassis/gimbal/shooter outputs, PB10 auxiliary output,
 *     PD11/PD12 calibration control outputs.
 *   - PB12/PB13/PB14 short-circuit inputs -> EXTI12/13/14, EXTI15_10 IRQ.
 *   - ADC1 scan PA0,PA1,PA2,PA3,PA4,PA7,PC0,PC2,PC3 -> DMA2_Stream0
 *     circular halfword, 9 samples; DMA transfer-complete IRQ invokes the
 *     callback registered through pm_hal_ops_t::adc_scan_start.
 *   - CAN1 PA11/PA12 AF9, CAN2 PB5/PB6 AF9, 1 Mbit/s at APB1 42 MHz.
 *   - USART1 PA9/PA10 AF7 921600 8N1, service protocol and shell.
 *   - USART6 PC6/PC7 AF8 115200 8N1, A5 and diagnostic loopback.
 *   - UART5 PC12/PD2 AF8 2 Mbit/s, MC protocol.
 *   - EasyFlash-compatible key/value store at 0x08040000 (see the .c file
 *     for the record format).
 *
 * All adapter and module buffers are statically allocated; the adapter never
 * calls malloc.  (newlib's snprintf, used by the PM shell, may reach its own
 * internal allocator through the linker-provided libnosys heap symbol.)
 */

/* Initialise clocks, GPIO, timers, UARTs, CAN, ADC/DMA, RNG and the
 * persistent environment store, then return the PM HAL.  Must be called
 * before pm_app_init(). */
const pm_hal_t *pm_board_stm32f4_init(void);

/* False when the 168 MHz PLL or the persistent store did not come up.  The
 * safe output levels are still programmed before this is reported. */
bool pm_board_stm32f4_ready(void);
void pm_board_stm32f4_stop(void);

/* Bind the application used by the EXTI short-circuit ISR and by the CAN RX
 * poll path.  Call after pm_app_start() succeeded. */
void pm_board_stm32f4_bind_app(struct pm_app *app);

/* Drain CAN1/CAN2 RX FIFO0 into pm_can_motor_rx() and release each mailbox.
 * Intended to be called from the main loop after pm_app_poll(). */
void pm_board_stm32f4_poll(struct pm_app *app);
rm_err_t pm_board_route_wire(const uint8_t *wire, size_t len);
void pm_board_stm32f4_receive_ack(const rm_frame_t *frame);

/* Pull received bytes from a UART ring: PM_UART_PROTOCOL (UART5),
 * PM_UART_A5 (USART6) or PM_UART_SHELL (USART1).  Returns 0 for an
 * unknown port. */
size_t pm_board_stm32f4_uart_read(uint8_t port, uint8_t *buf, size_t cap);

/* Number of bytes dropped because an RX ring was full (per port). */
uint32_t pm_board_stm32f4_uart_drops(uint8_t port);

#ifdef __cplusplus
}
#endif

#endif /* PM_BOARD_STM32F4_H */
