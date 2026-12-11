#include "pm/pm_protection.h"

#include <stdio.h>
#include <string.h>

static rm_err_t pm_protection_latch(pm_protection_t *prot, unsigned ch)
{
    char msg[PM_HAL_LOG_MAX];
    rm_err_t err = RM_OK;

    if (prot->ch[ch].latched != 0u) {
        return RM_OK;
    }
    prot->ch[ch].latched = 1u;
    prot->fault_seq[ch]++;
    prot->overcurrent_count[ch]++;
    err = pm_output_force_off(prot->out, ch);
    prot->off_pending[ch] = (err != RM_OK) ? 1u : 0u;
    (void)snprintf(msg, sizeof(msg),
                   "CH%d Trigger overload circuit protection!\r\n", (int)ch);
    (void)pm_hal_log(prot->hal, msg);
    return err;
}

void pm_protection_init(pm_protection_t *prot, const pm_hal_t *hal, pm_output_t *out)
{
    unsigned i;

    if (prot == NULL) {
        return;
    }
    (void)memset(prot, 0, sizeof(*prot));
    prot->hal = hal;
    prot->out = out;
    for (i = 0u; i < PM_PROTECTION_CHANNELS; ++i) {
        prot->ch[i].enabled = 1u;
        prot->ch[i].window_count = 0u;
        prot->ch[i].high_threshold = (int16_t)PM_PROT_DEFAULT_HIGH;
        prot->ch[i].low_threshold = (int16_t)PM_PROT_DEFAULT_LOW;
        prot->ch[i].budget = (float)PM_PROT_DEFAULT_LOW;
        prot->ch[i].reload = 0u;
        prot->ch[i].latched = 0u;
        prot->ch[i].shorted = 0u;
        prot->ch[i].reason = 0u;
    }
    prot->initialized = true;
}

void pm_protection_bind_output(pm_protection_t *prot, pm_output_t *out)
{
    if (prot != NULL) {
        prot->out = out;
    }
}

rm_err_t pm_protection_configure(pm_protection_t *prot, unsigned ch,
                                 int16_t high_threshold, int16_t low_threshold)
{
    pm_protection_ch_t *c;

    if ((prot == NULL) || (ch >= PM_PROTECTION_CHANNELS)) {
        return RM_ERR_PARAM;
    }
    if (high_threshold < low_threshold) {
        return RM_ERR_PARAM;
    }
    c = &prot->ch[ch];
    c->enabled = 1u;
    c->high_threshold = high_threshold;
    c->low_threshold = low_threshold;
    c->budget = (float)low_threshold;
    c->window_count = 0u;
    c->energy_accum = 0.0f;
    c->average_power = 0.0f;
    return RM_OK;
}

rm_err_t pm_protection_set_budget(pm_protection_t *prot, unsigned ch, float budget)
{
    if ((prot == NULL) || (ch >= PM_PROTECTION_CHANNELS)) {
        return RM_ERR_PARAM;
    }
    if (budget < (float)prot->ch[ch].low_threshold) {
        return RM_ERR_PARAM;
    }
    prot->ch[ch].budget = budget;
    return RM_OK;
}

rm_err_t pm_protection_reload_budget(pm_protection_t *prot, unsigned ch)
{
    unsigned i;

    if (prot == NULL) {
        return RM_ERR_PARAM;
    }
    if (ch == PM_OUT_ALL) {
        for (i = 0u; i < PM_PROTECTION_CHANNELS; ++i) {
            prot->ch[i].reload = 1u;
        }
        return RM_OK;
    }
    if (ch >= PM_PROTECTION_CHANNELS) {
        return RM_ERR_PARAM;
    }
    prot->ch[ch].reload = 1u;
    return RM_OK;
}

rm_err_t pm_protection_step(pm_protection_t *prot, unsigned ch, float voltage,
                            float current, uint32_t period_ms)
{
    pm_protection_ch_t *c;
    uint32_t window;

    if ((prot == NULL) || (ch >= PM_PROTECTION_CHANNELS)) {
        return RM_ERR_PARAM;
    }
    if (period_ms == 0u) {
        return RM_ERR_PARAM;
    }
    c = &prot->ch[ch];
    if (c->reload != 0u) {
        c->budget = (float)c->low_threshold;
        c->reload = 0u;
    }
    c->voltage = voltage;
    c->current = current;
    c->energy_accum += voltage * current;
    c->window_count++;

    window = PM_PROT_INTEGRATION_WINDOW_MS / period_ms;
    if (window == 0u) {
        window = 1u;
    }
    if ((uint32_t)c->window_count < window) {
        return RM_OK;
    }

    c->window_count = 0u;
    c->average_power = c->energy_accum /
                        ((float)PM_PROT_INTEGRATION_WINDOW_MS / (float)period_ms);
    c->energy_accum = 0.0f;

    if (c->enabled == 0u) {
        return RM_ERR_STATE;
    }
    if (c->latched != 0u) {
        uint8_t was_pending = prot->off_pending[ch];
        rm_err_t retry = pm_output_force_off(prot->out, ch);

        prot->off_pending[ch] = (retry != RM_OK) ? 1u : 0u;
        if ((was_pending != 0u) && (retry == RM_OK)) {
            prot->off_changed = 1u;
        }
        return (retry != RM_OK) ? retry : RM_ERR_STATE;
    }

    if (c->budget <= (float)c->low_threshold) {
        c->budget -= (c->average_power - (float)c->high_threshold) *
                     PM_PROT_BUDGET_SCALE;
        if (c->budget <= (float)c->low_threshold) {
            if (c->budget <= 0.0f) {
                c->budget = 0.0f;
            }
        } else {
            c->budget = (float)c->low_threshold;
        }
    } else {
        float drop = (c->average_power - (float)c->high_threshold) *
                     PM_PROT_BUDGET_SCALE;
        if (drop > 0.0f) {
            c->budget -= drop;
        }
    }

    if (c->budget <= 0.0f) {
        rm_err_t off_err = pm_protection_latch(prot, ch);
        return (off_err != RM_OK) ? off_err : RM_ERR_STATE;
    }
    return RM_OK;
}

rm_err_t pm_protection_comm_tick(pm_protection_t *prot, uint32_t now_ms,
                                 bool message_present)
{
    if (prot == NULL) {
        return RM_ERR_PARAM;
    }
    if (message_present) {
        prot->last_rx_ms = now_ms;
        prot->comm_lost = false;
        return RM_OK;
    }
    /* Signed difference: an RX timestamp newer than the poll's time sample
     * (or a 32-bit wrap) must not look like a timeout. */
    if ((int32_t)(now_ms - prot->last_rx_ms) >
        (int32_t)PM_PROT_COMM_TIMEOUT_MS) {
        if (!prot->comm_lost) {
            rm_err_t off_err;

            /* Shut down exactly once on the transition; later polls only
             * service the pending-off retries in pm_app_poll. */
            prot->comm_lost = true;
            off_err = pm_protection_all_off(prot);
            return (off_err != RM_OK) ? off_err : RM_ERR_TIMEOUT;
        }
        return RM_OK;
    }
    return RM_OK;
}

rm_err_t pm_protection_handle_short(pm_protection_t *prot, uint16_t line)
{
    unsigned ch;
    uint8_t reason;
    const char *msg;
    pm_protection_ch_t *c;
    rm_err_t err = RM_OK;
    rm_err_t one;

    if (prot == NULL) {
        return RM_ERR_PARAM;
    }
    switch (line) {
    case PM_EXTI_SHOOTER:
        ch = 2u;
        reason = 4u;
        msg = "Shooter Trigger short circuit protection!\r\n";
        break;
    case PM_EXTI_GIMBAL:
        ch = 1u;
        reason = 2u;
        msg = "Gimbal Trigger short circuit protection!\r\n";
        break;
    case PM_EXTI_CHASSIS:
        ch = 0u;
        reason = 1u;
        msg = "Chassis Trigger short circuit protection!\r\n";
        break;
    default:
        return RM_ERR_PARAM;
    }
    if (prot->short_reason == 0u) {
        prot->short_reason = reason;
    }
    c = &prot->ch[ch];
    c->reason = reason;
    c->shorted = 1u;
    c->latched = 1u;
    prot->fault_seq[ch]++;
    prot->short_count[ch]++;
    one = pm_hal_exti_clear(prot->hal, line);
    if ((one != RM_OK) && (err == RM_OK)) {
        err = one;
    }
    one = pm_output_force_off(prot->out, ch);
    prot->off_pending[ch] = (one != RM_OK) ? 1u : 0u;
    if ((one != RM_OK) && (err == RM_OK)) {
        err = one;
    }
    (void)pm_hal_log(prot->hal, msg);
    return err;
}

rm_err_t pm_protection_short_exti(pm_protection_t *prot)
{
    rm_err_t rc = RM_OK;
    bool any = false;

    if (prot == NULL) {
        return RM_ERR_PARAM;
    }
    if (pm_hal_exti_pending(prot->hal, PM_EXTI_SHOOTER)) {
        rm_err_t one = pm_protection_handle_short(prot, PM_EXTI_SHOOTER);
        if ((one != RM_OK) && (rc == RM_OK)) {
            rc = one;
        }
        any = true;
    }
    if (pm_hal_exti_pending(prot->hal, PM_EXTI_GIMBAL)) {
        rm_err_t one = pm_protection_handle_short(prot, PM_EXTI_GIMBAL);
        if ((one != RM_OK) && (rc == RM_OK)) {
            rc = one;
        }
        any = true;
    }
    if (pm_hal_exti_pending(prot->hal, PM_EXTI_CHASSIS)) {
        rm_err_t one = pm_protection_handle_short(prot, PM_EXTI_CHASSIS);
        if ((one != RM_OK) && (rc == RM_OK)) {
            rc = one;
        }
        any = true;
    }
    if (!any) {
        rc = RM_ERR_NOT_FOUND;
    }
    return rc;
}

bool pm_protection_is_latched(const pm_protection_t *prot, unsigned ch)
{
    if ((prot == NULL) || (ch >= PM_PROTECTION_CHANNELS)) {
        return false;
    }
    return prot->ch[ch].latched != 0u;
}

bool pm_protection_is_shorted(const pm_protection_t *prot, unsigned ch)
{
    if ((prot == NULL) || (ch >= PM_PROTECTION_CHANNELS)) {
        return false;
    }
    return prot->ch[ch].shorted != 0u;
}

uint8_t pm_protection_short_reason(const pm_protection_t *prot)
{
    return (prot == NULL) ? 0u : prot->short_reason;
}

rm_err_t pm_protection_clear(pm_protection_t *prot, unsigned ch)
{
    unsigned i;

    if (prot == NULL) {
        return RM_ERR_PARAM;
    }
    if (ch == PM_OUT_ALL) {
        prot->short_reason = 0u;
        for (i = 0u; i < PM_PROTECTION_CHANNELS; ++i) {
            prot->ch[i].latched = 0u;
            prot->ch[i].shorted = 0u;
            prot->ch[i].reason = 0u;
            prot->ch[i].budget = (float)prot->ch[i].low_threshold;
            prot->ch[i].energy_accum = 0.0f;
            prot->ch[i].window_count = 0u;
            prot->off_pending[i] = 0u;
        }
        return RM_OK;
    }
    if (ch >= PM_PROTECTION_CHANNELS) {
        return RM_ERR_PARAM;
    }
    prot->ch[ch].latched = 0u;
    prot->ch[ch].shorted = 0u;
    prot->ch[ch].reason = 0u;
    prot->ch[ch].budget = (float)prot->ch[ch].low_threshold;
    prot->ch[ch].energy_accum = 0.0f;
    prot->ch[ch].window_count = 0u;
    prot->off_pending[ch] = 0u;
    return RM_OK;
}

rm_err_t pm_protection_all_off(pm_protection_t *prot)
{
    unsigned i;
    rm_err_t rc;

    if (prot == NULL) {
        return RM_ERR_PARAM;
    }
    rc = pm_output_all_off(prot->out);
    for (i = 0u; i < PM_PROTECTION_CHANNELS; ++i) {
        prot->ch[i].latched = 1u;
        prot->off_pending[i] = (rc != RM_OK) ? 1u : 0u;
    }
    return rc;
}

rm_err_t pm_protection_retry_pending(pm_protection_t *prot)
{
    rm_err_t rc = RM_OK;
    unsigned i;

    if (prot == NULL) {
        return RM_ERR_PARAM;
    }
    for (i = 0u; i < PM_PROTECTION_CHANNELS; ++i) {
        if (prot->off_pending[i] != 0u) {
            rm_err_t one = pm_output_force_off(prot->out, i);
            prot->off_pending[i] = (one != RM_OK) ? 1u : 0u;
            if (one == RM_OK) {
                prot->off_changed = 1u;
            }
            if ((one != RM_OK) && (rc == RM_OK)) {
                rc = one;
            }
        }
    }
    return rc;
}

uint32_t pm_protection_short_count(const pm_protection_t *prot, unsigned ch)
{
    if ((prot == NULL) || (ch >= PM_PROTECTION_CHANNELS)) {
        return 0u;
    }
    return prot->short_count[ch];
}

uint32_t pm_protection_overcurrent_count(const pm_protection_t *prot, unsigned ch)
{
    if ((prot == NULL) || (ch >= PM_PROTECTION_CHANNELS)) {
        return 0u;
    }
    return prot->overcurrent_count[ch];
}
