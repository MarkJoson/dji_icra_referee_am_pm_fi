#include "am/am_led.h"

#include <string.h>

#include "rm/core/endian.h"

/*
 * Five armor color codes, in the original 0x50..0x54 order.  The RGB values
 * are inferred placeholders; the protocol only carries the color ID.
 */
const am_led_color_t am_led_palette[AM_LED_COLOR_COUNT] = {
    {0x50u, 0xFF0000u}, /* red    */
    {0x51u, 0x00FF00u}, /* green  */
    {0x52u, 0x0000FFu}, /* blue   */
    {0x53u, 0xFFFF00u}, /* yellow */
    {0x54u, 0xFF00FFu}  /* purple */
};

static const uint8_t k_pwm_timer[AM_LED_CHANNELS] = {3u, 3u, 4u, 4u};
static const uint8_t k_pwm_channel[AM_LED_CHANNELS] = {4u, 2u, 4u, 1u};

static bool am_led_color_is_valid(uint8_t color_id)
{
    return (color_id >= AM_LED_COLOR_FIRST) &&
           (color_id < (AM_LED_COLOR_FIRST + AM_LED_COLOR_COUNT));
}

uint32_t am_led_color_rgb(uint8_t color_id)
{
    size_t i;

    for (i = 0u; i < AM_LED_COLOR_COUNT; ++i) {
        if (am_led_palette[i].id == color_id) {
            return am_led_palette[i].rgb;
        }
    }
    return 0u;
}

static uint8_t am_led_global_brightness(const am_led_t *led)
{
    if (led->params == NULL) {
        return 0xFFu;
    }
    return am_params_brightness(led->params);
}

static rm_err_t am_led_apply_channel(am_led_t *led, uint8_t ch,
                                     uint32_t now_ms)
{
    uint8_t global = am_led_global_brightness(led);
    uint8_t local;
    uint32_t effective;
    uint16_t duty;

    if (led->fault) {
        local = AM_LED_FAULT_BRIGHTNESS;
    } else if (led->effect[ch] == AM_LED_EFFECT_BREATH) {
        uint32_t phase = (uint32_t)(now_ms - led->effect_start_ms) %
                         AM_LED_BREATH_PERIOD_MS;
        uint32_t triangle = (phase <= (AM_LED_BREATH_PERIOD_MS / 2u))
                                ? phase
                                : (AM_LED_BREATH_PERIOD_MS - phase);
        local = (uint8_t)(((uint32_t)led->brightness[ch] * triangle) /
                          (AM_LED_BREATH_PERIOD_MS / 2u));
    } else {
        local = led->brightness[ch];
    }

    effective = ((uint32_t)local * (uint32_t)global) / 0xFFu;
    duty = (uint16_t)((effective * 1000u) / 0xFFu);

    if ((led->hal == NULL) || (led->hal->tim_pwm_set_duty == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    return led->hal->tim_pwm_set_duty(led->hal->ctx, k_pwm_timer[ch],
                                      k_pwm_channel[ch], duty);
}

rm_err_t am_led_init(am_led_t *led, const am_hal_t *hal, am_params_t *params)
{
    uint8_t ch;

    if (led == NULL) {
        return RM_ERR_PARAM;
    }
    memset(led, 0, sizeof(*led));
    led->hal = hal;
    led->params = params;
    for (ch = 0u; ch < AM_LED_CHANNELS; ++ch) {
        led->color[ch] = AM_LED_COLOR_INVALID;
        led->brightness[ch] = 0u;
        led->effect[ch] = AM_LED_EFFECT_STEADY;
    }
    led->group_color = AM_LED_COLOR_INVALID;
    led->initialized = true;
    return RM_OK;
}

rm_err_t am_led_set_color(am_led_t *led, uint8_t ch, uint8_t color_id)
{
    if ((led == NULL) || (ch >= AM_LED_CHANNELS)) {
        return RM_ERR_PARAM;
    }
    if (!am_led_color_is_valid(color_id)) {
        return RM_ERR_PARAM;
    }
    led->color[ch] = color_id;
    return RM_OK;
}

rm_err_t am_led_set_brightness(am_led_t *led, uint8_t ch, uint8_t value)
{
    if ((led == NULL) || (ch >= AM_LED_CHANNELS)) {
        return RM_ERR_PARAM;
    }
    led->brightness[ch] = value;
    return RM_OK;
}

rm_err_t am_led_set_effect(am_led_t *led, uint8_t ch, uint16_t effect_id)
{
    if ((led == NULL) || (ch >= AM_LED_CHANNELS)) {
        return RM_ERR_PARAM;
    }
    if ((effect_id != AM_LED_EFFECT_STEADY) &&
        (effect_id != AM_LED_EFFECT_BREATH)) {
        return RM_ERR_PARAM;
    }
    led->effect[ch] = effect_id;
    led->effect_start_ms = am_hal_now_ms(led->hal);
    return RM_OK;
}

rm_err_t am_led_tick(am_led_t *led, uint32_t now_ms)
{
    uint8_t ch;
    rm_err_t err = RM_OK;

    if (led == NULL) {
        return RM_ERR_PARAM;
    }
    for (ch = 0u; ch < AM_LED_CHANNELS; ++ch) {
        rm_err_t ch_err = am_led_apply_channel(led, ch, now_ms);
        if ((ch_err != RM_OK) && (ch_err != RM_ERR_UNSUPPORTED)) {
            err = ch_err;
        }
    }
    return err;
}

rm_err_t am_led_on_command(am_led_t *led, uint16_t cmd, const uint8_t *payload,
                           size_t len)
{
    if ((led == NULL) || (payload == NULL)) {
        return RM_ERR_PARAM;
    }

    switch (cmd) {
    case AM_LED_CMD_CHANNEL:
        /* payload: mode, brightness_a, reserved, brightness_b */
        if (len != 4u) {
            return RM_ERR_LEN;
        }
        if (payload[0] == 1u) {
            led->brightness[0] = payload[1];
            led->brightness[1] = payload[3];
            led->effect[0] = AM_LED_EFFECT_STEADY;
            led->effect[1] = AM_LED_EFFECT_STEADY;
            led->effect_start_ms = am_hal_now_ms(led->hal);
        }
        return RM_OK;

    case AM_LED_CMD_FRAME_START:
        /* payload: magic u16, channel, color, scale f32, mode u32 */
        if (len < 12u) {
            return RM_ERR_LEN;
        }
        {
            uint8_t ch = payload[2];
            uint8_t color = payload[3];
            if (ch >= AM_LED_CHANNELS) {
                return RM_ERR_PARAM;
            }
            if (am_led_color_is_valid(color)) {
                led->color[ch] = color;
            }
            led->effect[ch] = AM_LED_EFFECT_STEADY;
            led->effect_start_ms = am_hal_now_ms(led->hal);
        }
        return RM_OK;

    case AM_LED_CMD_FRAME_DATA:
        /* payload: channel, then u16 brightness deltas (protocol chunk) */
        if ((len < 3u) || (len > 0x103u)) {
            return RM_ERR_LEN;
        }
        {
            uint8_t ch = payload[0];
            if (ch >= AM_LED_CHANNELS) {
                return RM_ERR_PARAM;
            }
            led->brightness[ch] = payload[1];
        }
        return RM_OK;

    case AM_LED_CMD_FRAME_END:
        if (len < 12u) {
            return RM_ERR_LEN;
        }
        {
            uint8_t ch = payload[2];
            if (ch >= AM_LED_CHANNELS) {
                return RM_ERR_PARAM;
            }
            led->effect[ch] = AM_LED_EFFECT_STEADY;
        }
        return RM_OK;

    case AM_LED_CMD_ERROR:
        led->fault = true;
        return RM_OK;

    case AM_LED_CMD_GROUP:
        if (len != 1u) {
            return RM_ERR_LEN;
        }
        led->group_color = (payload[0] < 3u) ? 6u : AM_LED_COLOR_INVALID;
        return RM_OK;

    default:
        return RM_ERR_UNSUPPORTED;
    }
}
