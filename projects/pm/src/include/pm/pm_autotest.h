#ifndef PM_AUTOTEST_H
#define PM_AUTOTEST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pm/pm_hal.h"
#include "pm/pm_power_sample.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PM_AUTOTEST_CHANNELS 3u
#define PM_AUTOTEST_ATTEMPTS 10u
#define PM_AUTOTEST_INTERVAL_MS 50u
#define PM_AUTOTEST_CURRENT_MIN 6.5f
#define PM_AUTOTEST_VOLTAGE_MIN 0.5f
#define PM_AUTOTEST_LOOPBACK_LEN 0x28u

typedef struct pm_autotest {
    const pm_hal_t *hal;
    uint8_t selfcheck_ok[PM_AUTOTEST_CHANNELS];
    bool loopback_ok;
    uint32_t comm_checks;
    uint32_t comm_failures;
    uint16_t period_ms;
    uint16_t length;
    uint16_t times;
    uint8_t seq;
    bool comm_pending;     /* first exchange runs on the next poll */
    uint32_t comm_last_ms; /* last exchange start, for period pacing   */
} pm_autotest_t;

void pm_autotest_init(pm_autotest_t *at, const pm_hal_t *hal);
rm_err_t pm_autotest_power_selfcheck(pm_autotest_t *at,
                                     const pm_power_sample_t *ps);
rm_err_t pm_autotest_loopback(pm_autotest_t *at, uint8_t port,
                              uint32_t timeout_ms);
rm_err_t pm_autotest_comm_start(pm_autotest_t *at, uint16_t period_ms,
                                uint16_t length, uint16_t times);
rm_err_t pm_autotest_comm_step(pm_autotest_t *at, bool echoed);
const uint8_t *pm_autotest_selfcheck_flags(const pm_autotest_t *at);

#ifdef __cplusplus
}
#endif

#endif /* PM_AUTOTEST_H */
