#ifndef MOCK_AM_HAL_H
#define MOCK_AM_HAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "am/am_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MOCK_AM_CAN_QUEUE 32u
#define MOCK_AM_CAN_DATA 8u
#define MOCK_AM_FLASH_FACTORY 0x4Cu
#define MOCK_AM_FLASH_USER 0xE0u
#define MOCK_AM_FLASH_BOOT 0x2Cu

typedef struct mock_am_can_msg {
    uint32_t id;
    uint8_t len;
    uint8_t data[MOCK_AM_CAN_DATA];
} mock_am_can_msg_t;

typedef struct mock_am_hal {
    am_hal_t hal;

    uint32_t now_ms;
    uint16_t *adc_buf;
    size_t adc_samples_per_ch;
    am_hal_adc_half_cb_t half_cb;
    am_hal_adc_full_cb_t full_cb;
    void *adc_user;

    uint16_t pwm[2][4]; /* [timer-3][channel-1], permille */
    bool reset_called;
    bool fault;
    bool option_repaired;
    bool flash_write_fail; /* test control: force flash_write_page to fail */

    mock_am_can_msg_t can[MOCK_AM_CAN_QUEUE];
    size_t can_head;
    size_t can_count;
    uint32_t can_dropped;

    uint8_t uid[12];
    uint8_t flash_factory[MOCK_AM_FLASH_FACTORY];
    uint8_t flash_user[MOCK_AM_FLASH_USER];
    uint8_t flash_user_backup[MOCK_AM_FLASH_USER];
    uint8_t flash_boot[MOCK_AM_FLASH_BOOT];
} mock_am_hal_t;

void mock_am_hal_init(mock_am_hal_t *m);
const am_hal_t *mock_am_hal_ops(mock_am_hal_t *m);

/* Test controls. */
void mock_am_hal_advance(mock_am_hal_t *m, uint32_t ms);
void mock_am_hal_fire_half(mock_am_hal_t *m);
void mock_am_hal_fire_full(mock_am_hal_t *m);
size_t mock_am_hal_can_count(const mock_am_hal_t *m);
const mock_am_can_msg_t *mock_am_hal_can_at(const mock_am_hal_t *m, size_t i);
void mock_am_hal_can_clear(mock_am_hal_t *m);

#ifdef __cplusplus
}
#endif

#endif /* MOCK_AM_HAL_H */
