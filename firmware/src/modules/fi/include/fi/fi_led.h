#ifndef FI_LED_H
#define FI_LED_H

#include <stdbool.h>
#include <stdint.h>

#include "fi/fi_hal.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FI_LED_MODE_BYTES 7u

/*
 * FI LED domain.
 *
 * RGB channels are GPIOB PB5/PB3/PB4 (masks 0x20/0x08/0x10).  The reference
 * 080047EC(arg_pb5, arg_pb3, arg_pb4) writes a high level when the argument
 * is non-zero; LED polarity is handled by the board description.
 *
 * PA1/PA0 (masks 0x02/0x01) are the 500 ms alternating blink outputs.
 */
typedef struct {
    const fi_hal_t *hal;
    uint8_t mode[FI_LED_MODE_BYTES]; /* 0x20000140[0..6] */
    bool blink_phase;
} fi_led_t;

void fi_led_init(fi_led_t *led, const fi_hal_t *hal);

/* Raw electrical level apply; skipped when mode[0] == 1 (reference guard). */
rm_err_t fi_led_apply(fi_led_t *led, uint8_t pb5, uint8_t pb3, uint8_t pb4);

/* Command 0x05: store the 3 mode bytes and apply them. */
rm_err_t fi_led_set_mode(fi_led_t *led, uint8_t a, uint8_t b, uint8_t c);

/* Command 0x2B: payload[0] must be 1; payload[1]=PB5, payload[2]=PB3,
 * payload[3]=PB4 (reference 08006898). */
rm_err_t fi_led_direct(fi_led_t *led, const uint8_t payload[4]);

/* 500 ms scheduler hook: alternates PA0/PA1. */
rm_err_t fi_led_blink_tick(fi_led_t *led);

#ifdef __cplusplus
}
#endif

#endif /* FI_LED_H */
