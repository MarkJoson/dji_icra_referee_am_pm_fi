#ifndef AM_BOARD_STM32F3_H
#define AM_BOARD_STM32F3_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "am/am_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

struct am_app;

/*
 * AM board adapter: STM32F303CB reference layout, direct CMSIS/register
 * access (no STM32Cube HAL driver sources).  See reports/AM_report.md and
 * reports/AM_verification.md for the recovered hardware map.
 *
 * Clock tree: HSE 8 MHz -> PLL x6 -> 48 MHz SYSCLK; AHB /1, APB1 /2
 * (24 MHz, within the F303 36 MHz limit and used as the CAN bit-time clock),
 * APB2 /1.  Flash 2 WS + prefetch (ACR = 0x12, the value the reference
 * programs; 1 WS is also legal at 48 MHz).  SysTick is the 1 ms time base
 * (LOAD = 48000 - 1).
 *
 * CAN1 (0x40006400), classic frames:
 *   - PB8 = CAN1_RX, PB9 = CAN1_TX, AF9 (AM_verification.md item 10: the
 *     reference uses GPIOB pin 8/9 AF9, not PA11/PA12).  PA11/PA12 are the
 *     HardFault indicator outputs instead.
 *   - bit timing 1 Mbit/s from PCLK1 24 MHz: prescaler 3 (125 ns tq),
 *     BS1=4 tq, BS2=3 tq, SJW=1 tq (BTR = 0x00230002, 62.5 % sample
 *     point).  The report leaves the final bit rate [OPEN]; 1 Mbit/s is the
 *     RoboMaster bus rate.
 *   - RX filters (FIFO0, mask mode, 32-bit scale), written exactly as the
 *     recovered CAN_FilterInit values:
 *       filter 0: id 0x2800 + (robot_type << 5), mask 0x1FC0
 *       filter 1: id 0x4A00,                    mask 0x2A00
 *       filter 2: id 0x4800 + (robot_type << 5), mask 0x6A00
 *     The 16-bit values are the bxCAN high-halfword (STID/RTR/IDE) encodings
 *     used by the reference; they are not 11-bit IDs.
 *   - CAN1 RX0 IRQ is enabled.  TX and SCE vectors are provided as strong
 *     handlers but their interrupt sources are not enabled.
 *
 * ADC: ADC1..ADC4 at 0x50000000/100/400/500, one regular channel each,
 * continuous conversion with the F303 default DMA request mapping
 * (ADC1 -> DMA1_CH1, ADC2 -> DMA2_CH1, ADC4 -> DMA2_CH2, ADC3 -> DMA2_CH5;
 * memory increment, halfword, circular, transfer-complete interrupt).  The
 * supplied buffer is 4 x samples_per_ch uint16_t, channel-major.  A "half"
 * callback is emitted once channels 0 and 1 have each completed a
 * samples_per_ch block, a "full" callback once channels 2 and 3 have.
 *
 *   Recovered regular-channel numbers (0800BB34): ADC1 ch3, ADC2 ch3,
 *   ADC3 ch1, ADC4 ch3.  The analog pin mux is not in the recovered init
 *   path, so the pins below are a documented [INFERRED] choice on the
 *   F303CB LQFP48 package:
 *       ADC1_IN3 -> PA2, ADC2_IN3 -> PA6, ADC3_IN1 -> PB1, ADC4_IN3 -> PB12
 *   (PC2, the F303 ADC4_IN3 alternate, is not bonded out on LQFP48.)
 *   ADC clock: RCC_CFGR2 ADCPRE12/34 = PLL /1 (48 MHz).
 *
 * LEDs: TIM3/TIM4 PWM.  The reference pin init (0800A300) assigns only
 *   PB5 = TIM3_CH2 and PB6 = TIM4_CH1, both AF2; those are programmed here.
 *   AM logical channels use TIM3_CH4/TIM3_CH2/TIM4_CH4/TIM4_CH1 (am_led.c).
 *   TIM3_CH4 and TIM4_CH4 have no pin assigned in the reference: PB9, the
 *   only other F303CB TIM4_CH4 option, is CAN1_TX, and TIM3_CH4/PB1 has no
 *   reference evidence.  Their CCRs are still programmable through
 *   tim_pwm_set_duty() (the original also initializes those compare
 *   channels); no output pin is muxed for them.
 *   Period: PSC=47, ARR=999 -> 1 kHz at the 48 MHz timer clock; duty is
 *   written directly as CCR in permille.  All four CCRs are 0 at boot.
 *
 * Flash (STM32F303CB, 2 KiB pages):
 *   factory       0x0801E000  (logical 0x4C bytes)
 *   user          0x0801F800  (logical 0xE0 bytes)
 *   boot meta     0x08004800  (logical 0x2C bytes, bootloader hand-off)
 *   user backup   0x0801F000  (logical 0xE0 bytes; spare page used by the
 *                              AM params three-copy transaction)
 *   The application window ends at 0x0801E000, so none of these pages
 *   overlaps .text/.data.  The backup page 0x0801F000..0x0801F7FF is
 *   distinct from factory (0x0801E000..0x0801E7FF) and user
 *   (0x0801F800..0x0801FFFF).
 *
 * All adapter and transport buffers are statically allocated; the adapter
 * never calls malloc.
 */

/* Initialise clocks, SysTick, GPIO, PWM, ADC/DMA and CAN1, then return the
 * AM HAL.  Must be called before am_app_init()/am_app_start().  The LED
 * outputs are kept at 0 permille and PA11/PA12 low as soon as the GPIO
 * clocks are on, before any clock/PLL wait. */
const am_hal_t *am_board_stm32f3_init(void);

/* False when the HSE/PLL or the CAN initialisation did not reach its ready
 * state.  The safe output levels are still programmed before this is
 * reported. */
bool am_board_stm32f3_ready(void);

/* Install the CAN RX filters for app->params.record.group and enable
 * the CAN1 RX0 interrupt.  Call after am_app_start() succeeded. */
bool am_board_stm32f3_bind_app(struct am_app *app);

/* Pop one classic CAN frame accepted into FIFO0.  Returns false when no
 * frame is pending.  dlc is clamped to 8 and data must hold 8 bytes. */
bool am_board_stm32f3_can_read(uint32_t *id, uint8_t data[8], uint8_t *len);

/* Frames dropped because the software RX ring was full, and frames lost to
 * a hardware FIFO overrun. */
uint32_t am_board_stm32f3_can_rx_drops(void);

/* CAN1_ERRIE/SCE is not enabled; exposed for diagnostics. */
uint32_t am_board_stm32f3_can_errors(void);

/* Wire frames dropped by the board transport: reassembly restart/overflow,
 * outbound fragment-queue overflow and rejected fragments.  Frame-level
 * events only; a damaged frame can be counted at more than one resync
 * candidate.  Bytes skipped while resynchronising are counted separately.
 * Implemented in am_arm_board_main.c. */
uint32_t am_board_wire_drops(void);
uint32_t am_board_wire_drop_bytes(void);

#ifdef __cplusplus
}
#endif

#endif /* AM_BOARD_STM32F3_H */
