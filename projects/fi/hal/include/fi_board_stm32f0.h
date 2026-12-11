#ifndef FI_BOARD_STM32F0_H
#define FI_BOARD_STM32F0_H

#include <stdbool.h>

#include "fi/fi_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

struct fi_app;

/* Initialise clocks, GPIO, SPI1, CAN1, SysTick and return the FI HAL. */
const fi_hal_t *fi_board_stm32f0_init(void);
/* False when the 48 MHz PLL or CAN init did not reach its ready state. */
bool fi_board_stm32f0_ready(void);

/* Drain CAN1 RX FIFO0 into the application reassembler. */
void fi_board_stm32f0_poll(struct fi_app *app);

/* Bind the app used by the RFID EXTI interrupt. */
void fi_board_stm32f0_bind_app(struct fi_app *app);
/* Last error returned by the CAN reassembler (observable backpressure). */
rm_err_t fi_board_stm32f0_last_rx_error(void);
rm_err_t fi_board_stm32f0_last_tx_error(void);
/* Permanently dropped record frames plus failed-retry entries discarded
 * because the retry ring was full. */
uint32_t fi_board_stm32f0_failed_records(void);

#ifdef __cplusplus
}
#endif

#endif /* FI_BOARD_STM32F0_H */
