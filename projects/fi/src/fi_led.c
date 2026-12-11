#include "fi/fi_led.h"

#include <string.h>

void fi_led_init(fi_led_t *led, const fi_hal_t *hal)
{
    if (led == NULL) {
        return;
    }
    memset(led, 0, sizeof(*led));
    led->hal = hal;
}

static rm_err_t led_write_outputs(fi_led_t *led, uint8_t pb5, uint8_t pb3,
                                  uint8_t pb4)
{
    rm_err_t err;
    rm_err_t first = RM_OK;

    err = fi_hal_gpio_write(led->hal, FI_HAL_GPIOB, FI_HAL_PB5, pb5 != 0u);
    if ((err != RM_OK) && (first == RM_OK)) {
        first = err;
    }
    err = fi_hal_gpio_write(led->hal, FI_HAL_GPIOB, FI_HAL_PB3, pb3 != 0u);
    if ((err != RM_OK) && (first == RM_OK)) {
        first = err;
    }
    err = fi_hal_gpio_write(led->hal, FI_HAL_GPIOB, FI_HAL_PB4, pb4 != 0u);
    if ((err != RM_OK) && (first == RM_OK)) {
        first = err;
    }
    return first;
}

rm_err_t fi_led_apply(fi_led_t *led, uint8_t pb5, uint8_t pb3, uint8_t pb4)
{
    if (led == NULL) {
        return RM_ERR_PARAM;
    }
    /* Reference 080047EC: mode byte 1 freezes the channel outputs. */
    if (led->mode[0] == 1u) {
        return RM_OK;
    }
    return led_write_outputs(led, pb5, pb3, pb4);
}

rm_err_t fi_led_set_mode(fi_led_t *led, uint8_t a, uint8_t b, uint8_t c)
{
    if (led == NULL) {
        return RM_ERR_PARAM;
    }
    led->mode[0] = a;
    led->mode[1] = b;
    led->mode[2] = c;
    /* 0x05 configures and applies the RGB mask directly; the mode[0]==1
     * freeze guard belongs to the blink path, not this command. */
    return led_write_outputs(led, a, b, c);
}

rm_err_t fi_led_direct(fi_led_t *led, const uint8_t payload[4])
{
    if ((led == NULL) || (payload == NULL)) {
        return RM_ERR_PARAM;
    }

    led->mode[0] = payload[0];
    if (payload[0] != 1u) {
        return RM_OK; /* selector not 1: reference ignores the request */
    }

    /* Direct 0x2B mapping: +0xF selector, +0x10 PB5, +0x11 PB3, +0x12 PB4.
     * The reference writes the pins directly, bypassing the mode[0] guard. */
    return led_write_outputs(led, payload[1], payload[2], payload[3]);
}

rm_err_t fi_led_blink_tick(fi_led_t *led)
{
    rm_err_t err1;
    rm_err_t err2;

    if (led == NULL) {
        return RM_ERR_PARAM;
    }

    led->blink_phase = !led->blink_phase;
    err1 = fi_hal_gpio_write(led->hal, FI_HAL_GPIOA, FI_HAL_PA1,
                             led->blink_phase);
    err2 = fi_hal_gpio_write(led->hal, FI_HAL_GPIOA, FI_HAL_PA0,
                             !led->blink_phase);
    if (err1 != RM_OK) {
        return err1;
    }
    return err2;
}
