#ifndef PM_PROTECTION_H
#define PM_PROTECTION_H

#include <stdbool.h>
#include <stdint.h>

#include "pm/pm_hal.h"
#include "pm/pm_output.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PM_PROTECTION_CHANNELS 3u
#define PM_PROT_INTEGRATION_WINDOW_MS 100u
#define PM_PROT_BUDGET_SCALE 0.1f
#define PM_PROT_DEFAULT_HIGH 80
#define PM_PROT_DEFAULT_LOW 60
#define PM_PROT_COMM_TIMEOUT_MS 2500u

typedef struct pm_protection_ch {
    uint8_t enabled;       /* +0x00 */
    uint8_t window_count;  /* +0x01 */
    int16_t high_threshold;/* +0x02, default 80 */
    int16_t low_threshold; /* +0x04, default 60 */
    float voltage;         /* +0x08 */
    float current;         /* +0x0C */
    float energy_accum;    /* +0x10 V*I accumulator */
    float average_power;   /* +0x14 */
    float budget;          /* +0x18, default 60, decreases under overload */
    uint8_t reload;        /* +0x1C */
    uint8_t latched;       /* +0x1D */
    uint8_t shorted;       /* +0x1E */
    uint8_t reason;        /* +0x1F 4/2/1 for Shooter/Gimbal/Chassis */
} pm_protection_ch_t;

RM_STATIC_ASSERT(sizeof(pm_protection_ch_t) == 0x20u,
                 "protection channel block must be 0x20 bytes");

typedef struct pm_protection {
    pm_protection_ch_t ch[PM_PROTECTION_CHANNELS];
    uint32_t short_count[PM_PROTECTION_CHANNELS];
    uint32_t overcurrent_count[PM_PROTECTION_CHANNELS];
    uint32_t fault_seq[PM_PROTECTION_CHANNELS]; /* increments on every latch */
    uint8_t off_pending[PM_PROTECTION_CHANNELS]; /* shutdown write not confirmed */
    uint8_t off_changed; /* a retry changed the pin since the last report */
    uint32_t last_rx_ms;
    uint8_t short_reason;
    bool comm_lost;
    bool initialized;
    const pm_hal_t *hal;
    pm_output_t *out;
} pm_protection_t;

void pm_protection_init(pm_protection_t *prot, const pm_hal_t *hal, pm_output_t *out);
void pm_protection_bind_output(pm_protection_t *prot, pm_output_t *out);
rm_err_t pm_protection_configure(pm_protection_t *prot, unsigned ch,
                                 int16_t high_threshold, int16_t low_threshold);
rm_err_t pm_protection_set_budget(pm_protection_t *prot, unsigned ch, float budget);
rm_err_t pm_protection_reload_budget(pm_protection_t *prot, unsigned ch);

/* V*I integration with a 100 ms / period window.  Returns RM_OK when the
 * sample was accumulated (window may still be open), RM_ERR_STATE when the
 * channel is disabled or latched. */
rm_err_t pm_protection_step(pm_protection_t *prot, unsigned ch, float voltage,
                            float current, uint32_t period_ms);

/* 2500 ms communication watchdog; message_present resets the deadline. */
rm_err_t pm_protection_comm_tick(pm_protection_t *prot, uint32_t now_ms,
                                 bool message_present);

/* Short-circuit EXTI handling.  Priority is Shooter(0x1000, reason 4),
 * Gimbal(0x4000, reason 2), Chassis(0x2000, reason 1). */
rm_err_t pm_protection_short_exti(pm_protection_t *prot);
rm_err_t pm_protection_handle_short(pm_protection_t *prot, uint16_t line);

/* Retry any channel whose previous GPIO shutdown write failed. */
rm_err_t pm_protection_retry_pending(pm_protection_t *prot);

bool pm_protection_is_latched(const pm_protection_t *prot, unsigned ch);
bool pm_protection_is_shorted(const pm_protection_t *prot, unsigned ch);
uint8_t pm_protection_short_reason(const pm_protection_t *prot);
rm_err_t pm_protection_clear(pm_protection_t *prot, unsigned ch);
rm_err_t pm_protection_all_off(pm_protection_t *prot);
uint32_t pm_protection_short_count(const pm_protection_t *prot, unsigned ch);
uint32_t pm_protection_overcurrent_count(const pm_protection_t *prot, unsigned ch);

#ifdef __cplusplus
}
#endif

#endif /* PM_PROTECTION_H */
