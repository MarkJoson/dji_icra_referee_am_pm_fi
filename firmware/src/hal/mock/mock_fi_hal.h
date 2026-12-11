#ifndef MOCK_FI_HAL_H
#define MOCK_FI_HAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fi/fi_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MOCK_FI_FLASH_SIZE 0x800u
#define MOCK_FI_CAN_QUEUE 16u

typedef struct mock_fi_can {
    uint32_t id;
    uint8_t len;
    uint8_t data[8];
} mock_fi_can_t;

typedef struct mock_fi_hal {
    fi_hal_t hal;
    uint32_t now_ms;
    uint8_t flash[MOCK_FI_FLASH_SIZE];
    uint8_t uid[12];
    mock_fi_can_t can[MOCK_FI_CAN_QUEUE];
    size_t can_count;
    uint16_t gpio_state[2];
    uint8_t spi_rx;
    uint32_t reset_count;
    bool cs;
    bool reset;
} mock_fi_hal_t;

void mock_fi_hal_init(mock_fi_hal_t *m);
const fi_hal_t *mock_fi_hal_ops(mock_fi_hal_t *m);
void mock_fi_hal_advance(mock_fi_hal_t *m, uint32_t ms);

#ifdef __cplusplus
}
#endif

#endif /* MOCK_FI_HAL_H */
