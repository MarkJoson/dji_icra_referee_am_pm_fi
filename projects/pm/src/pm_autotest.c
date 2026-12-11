#include "pm/pm_autotest.h"

#include <string.h>

/* Communication self-test bounds: payload up to the 0x200 protocol maximum,
 * at most 0x1E (30) rounds, period 1..50 ms (checked with literals above). */
#define PM_AUTOTEST_MAX_LENGTH 0x200u
#define PM_AUTOTEST_MAX_TIMES 0x1Eu

void pm_autotest_init(pm_autotest_t *at, const pm_hal_t *hal)
{
    if (at == NULL) {
        return;
    }
    (void)memset(at, 0, sizeof(*at));
    at->hal = hal;
}

rm_err_t pm_autotest_power_selfcheck(pm_autotest_t *at,
                                     const pm_power_sample_t *ps)
{
    unsigned attempt;
    unsigned ch;
    const float *values;

    if ((at == NULL) || (ps == NULL)) {
        return RM_ERR_PARAM;
    }
    values = pm_power_sample_values(ps);
    for (attempt = 0u; attempt < PM_AUTOTEST_ATTEMPTS; ++attempt) {
        unsigned failed = 0u;
        for (ch = 0u; ch < PM_AUTOTEST_CHANNELS; ++ch) {
            float voltage = values[ch * 3u];
            float current = values[(ch * 3u) + 1u];
            if (ps->override[ch].flag != 0u) {
                voltage = ps->override[ch].voltage;
                current = ps->override[ch].current;
            }
            if ((current >= PM_AUTOTEST_CURRENT_MIN) ||
                (voltage >= PM_AUTOTEST_VOLTAGE_MIN)) {
                at->selfcheck_ok[ch] = 1u;
            } else {
                at->selfcheck_ok[ch] = 0u;
                failed++;
            }
        }
        if (failed == 0u) {
            return RM_OK;
        }
        pm_hal_delay_ms(at->hal, PM_AUTOTEST_INTERVAL_MS);
    }
    return RM_ERR_STATE;
}

rm_err_t pm_autotest_loopback(pm_autotest_t *at, uint8_t port,
                              uint32_t timeout_ms)
{
    /* PM 7.0.0.2 flash 0x08031f60. */
    static const uint8_t tx[40] = {
        1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,0,
        0x10,0x20,0x30,0x40,0x50,0x60,0x70,0x80,
        0x90,0xa0,0xb0,0xc0,0xd0,0xe0,0xf0,0,
        0xaa,0x55,0xa5,0x5a,0xff,0xff,0,0
    };
    uint8_t rx[sizeof(tx)];
    (void)port;
    if (at == NULL) {
        return RM_ERR_PARAM;
    }
    at->comm_checks++;
    at->loopback_ok = false;
    for (unsigned attempt = 0u; attempt < 3u; ++attempt) {
        size_t count = 0u;
        if (pm_hal_test_exchange(at->hal, tx, sizeof(tx), rx, sizeof(rx),
                                 &count, timeout_ms) == RM_OK &&
            count == sizeof(tx) && memcmp(rx, tx, count) == 0) {
            at->loopback_ok = true;
            break;
        }
    }
    if (!at->loopback_ok) {
        at->comm_failures++;
        return RM_ERR_TIMEOUT;
    }
    return RM_OK;
}

rm_err_t pm_autotest_comm_start(pm_autotest_t *at, uint16_t period_ms,
                                uint16_t length, uint16_t times)
{
    if (at == NULL) {
        return RM_ERR_PARAM;
    }
    if ((period_ms == 0u) || (period_ms > 50u) || (length == 0u) ||
        (length > PM_AUTOTEST_MAX_LENGTH) || (times == 0u) ||
        (times > PM_AUTOTEST_MAX_TIMES)) {
        return RM_ERR_PARAM;
    }
    at->period_ms = period_ms;
    at->length = length;
    at->times = times;
    at->seq = 0u;
    at->comm_checks = 0u;
    at->comm_failures = 0u;
    at->comm_pending = true;
    at->comm_last_ms = 0u;
    return RM_OK;
}

rm_err_t pm_autotest_comm_step(pm_autotest_t *at, bool echoed)
{
    if (at == NULL) {
        return RM_ERR_PARAM;
    }
    at->comm_checks++;
    at->seq++;
    if (!echoed) {
        at->comm_failures++;
        return RM_ERR_IO;
    }
    return RM_OK;
}

const uint8_t *pm_autotest_selfcheck_flags(const pm_autotest_t *at)
{
    return (at == NULL) ? NULL : at->selfcheck_ok;
}
