#ifndef MOCK_PM_HAL_H
#define MOCK_PM_HAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pm/pm_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MOCK_PM_CAN_DEPTH 64u
#define MOCK_PM_FRAME_DEPTH 32u
#define MOCK_PM_ENV_DEPTH 16u
#define MOCK_PM_ENV_DATA 128u

typedef struct mock_pm_can {
    uint8_t bus;
    uint32_t id;
    uint8_t len;
    uint8_t data[8];
} mock_pm_can_t;

typedef struct mock_pm_frame {
    rm_addr_t receiver;
    uint16_t cmd;
    size_t len;
    uint8_t data[256];
} mock_pm_frame_t;

typedef struct mock_pm_env {
    char key[32];
    uint8_t data[MOCK_PM_ENV_DATA];
    size_t len;
    bool used;
} mock_pm_env_t;

typedef struct mock_pm_hal {
    pm_hal_t hal;
    uint32_t now_ms;
    pm_adc_frame_cb_t adc_cb;
    void *adc_user;
    bool gpio[3][16];
    bool fail_gpio;
    uint16_t fail_gpio_mask; /* per-pin write failures, bit = pin number */
    uint16_t readback_high_mask; /* force readback high for selected pins */
    bool fail_gpio_read;
    bool fail_env_set;
    void (*gpio_write_hook)(void *user);
    void *gpio_write_user;
    void (*env_get_hook)(void *user);
    void *env_get_user;
    uint16_t exti;
    mock_pm_can_t can[MOCK_PM_CAN_DEPTH];
    size_t can_count;
    mock_pm_frame_t frames[MOCK_PM_FRAME_DEPTH];
    size_t frame_count;
    mock_pm_env_t env[MOCK_PM_ENV_DEPTH];
    uint8_t uid[12];
    uint32_t rng_state;
    uint32_t reset_count;
    uint32_t log_count;
    uint8_t test_rx[64];
    size_t test_rx_len;
} mock_pm_hal_t;

void mock_pm_hal_init(mock_pm_hal_t *m);
const pm_hal_t *mock_pm_hal_ops(mock_pm_hal_t *m);
void mock_pm_hal_advance(mock_pm_hal_t *m, uint32_t ms);
void mock_pm_hal_fire_adc(mock_pm_hal_t *m, const uint16_t *samples,
                          size_t count);

#ifdef __cplusplus
}
#endif

#endif /* MOCK_PM_HAL_H */
