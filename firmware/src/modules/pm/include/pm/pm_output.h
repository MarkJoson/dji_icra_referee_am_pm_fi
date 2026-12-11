#ifndef PM_OUTPUT_H
#define PM_OUTPUT_H

#include <stdbool.h>
#include <stdint.h>

#include "pm/pm_hal.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Channel identifiers understood by the output API. */
#define PM_OUT_CHASSIS 0u
#define PM_OUT_GIMBAL 1u
#define PM_OUT_SHOOTER 2u
#define PM_OUT_CHANNEL4 4u
#define PM_OUT_ALL 0xFFu

/* Firmware semantics: 2 = ON, 1 = OFF, 0 = ignore. */
#define PM_OUT_OFF 1u
#define PM_OUT_ON 2u

typedef struct pm_output {
    const pm_hal_t *hal;
    uint8_t state[3]; /* 0 = off, 1 = on */
} pm_output_t;

rm_err_t pm_output_init(pm_output_t *out, const pm_hal_t *hal);
rm_err_t pm_output_set(pm_output_t *out, uint8_t ch, uint8_t state);
rm_err_t pm_output_all_off(pm_output_t *out);
rm_err_t pm_output_force_off(pm_output_t *out, unsigned ch);
uint8_t pm_output_state(const pm_output_t *out, unsigned ch);
/* Reads the actual pin and reports a HAL read failure instead of guessing. */
rm_err_t pm_output_read_state(const pm_output_t *out, unsigned ch,
                              uint8_t *state);
uint32_t pm_output_status_mask(const pm_output_t *out);
rm_err_t pm_output_trigger(pm_output_t *out, unsigned ch);

#ifdef __cplusplus
}
#endif

#endif /* PM_OUTPUT_H */
