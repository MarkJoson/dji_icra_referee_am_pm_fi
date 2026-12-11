#ifndef AM_LED_H
#define AM_LED_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "am/am_hal.h"
#include "am/am_params.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Armor LED effects (reconstruction of AM app_led: EffectLed 0x08006D74,
 * 5-color table 0x0800B72C, breathing 0x0800B8D4, masked send 0x0800B0D8).
 *
 * Color IDs 0x50..0x54 are the five armor color codes returned by the
 * original robot-type lookup.  RGB values are [INFERRED] (the original only
 * forwards color IDs over the LED frames); the IDs and their order are
 * preserved.
 *
 * Effect IDs are preserved as opaque 16-bit identifiers.  The original
 * stored thumb function pointers 0x08006D3C|1 (steady CCR update) and
 * 0x0800B8D4|1 (breathing) in its scheme table; the low halves are kept here
 * so command/frame state remains recognizable.  They are IDs, never used as
 * call addresses.
 *
 * PWM mapping [INFERRED]: logical armor channels 0..3 drive
 *   TIM3_CH4, TIM3_CH2, TIM4_CH4, TIM4_CH1
 * (the original directly wrote TIM3 CCR 0x40000438 and TIM4 CCR 0x40000834
 * and configured OC2/OC4 pairs in board_pwm_tim8_tim1_init).
 *
 * Duty is expressed in permille (0..1000), matching the original
 * brightness * 1000 / 255 scaling.
 */

#define AM_LED_CHANNELS 4u
#define AM_LED_COLOR_FIRST 0x50u
#define AM_LED_COLOR_COUNT 5u
#define AM_LED_COLOR_INVALID 0xFFu

#define AM_LED_EFFECT_STEADY 0x6D3Du
#define AM_LED_EFFECT_BREATH 0xB8D5u
#define AM_LED_BREATH_PERIOD_MS 2000u
#define AM_LED_FAULT_BRIGHTNESS 0xFFu

/* One data part of the reference LED burst: 3-byte header (channel + u16
 * offset) plus 128 x i16 deltas = 0x103 bytes. */
#define AM_LED_FRAME_DATA_SIZE 0x103u

#define AM_LED_CMD_CHANNEL 0x002Bu
#define AM_LED_CMD_FRAME_START 0x100Bu
#define AM_LED_CMD_FRAME_DATA 0x100Cu
#define AM_LED_CMD_FRAME_END 0x100Du
#define AM_LED_CMD_ERROR 0x1102u
#define AM_LED_CMD_GROUP 0x002Eu

typedef struct am_led_color {
    uint8_t id;
    uint32_t rgb;
} am_led_color_t;

extern const am_led_color_t am_led_palette[AM_LED_COLOR_COUNT];

typedef struct am_led {
    const am_hal_t *hal;
    am_params_t *params;
    uint8_t color[AM_LED_CHANNELS];      /* color ID 0x50..0x54         */
    uint8_t brightness[AM_LED_CHANNELS]; /* 0..255                      */
    uint16_t effect[AM_LED_CHANNELS];    /* AM_LED_EFFECT_*             */
    uint8_t group_color;                 /* 0x2E module group/color     */
    bool fault;
    uint32_t effect_start_ms;
    bool initialized;
} am_led_t;

rm_err_t am_led_init(am_led_t *led, const am_hal_t *hal, am_params_t *params);
rm_err_t am_led_set_color(am_led_t *led, uint8_t ch, uint8_t color_id);
rm_err_t am_led_set_brightness(am_led_t *led, uint8_t ch, uint8_t value);
rm_err_t am_led_set_effect(am_led_t *led, uint8_t ch, uint16_t effect_id);
rm_err_t am_led_tick(am_led_t *led, uint32_t now_ms);

/* LED-related command handlers: 0x2B, 0x100B, 0x100C, 0x100D, 0x1102.
 * Length is validated here as well as in the dispatch table. */
rm_err_t am_led_on_command(am_led_t *led, uint16_t cmd, const uint8_t *payload,
                           size_t len);

uint32_t am_led_color_rgb(uint8_t color_id);

#ifdef __cplusplus
}
#endif

#endif /* AM_LED_H */
