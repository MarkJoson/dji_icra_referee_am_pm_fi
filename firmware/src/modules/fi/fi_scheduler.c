#include "fi/fi_scheduler.h"

#include <string.h>

static rm_err_t slot_for_period(uint32_t period_ms, size_t *slot)
{
    switch (period_ms) {
    case 10u:
        *slot = FI_SCHED_WORK_10MS;
        return RM_OK;
    case 100u:
        *slot = FI_SCHED_WORK_100MS;
        return RM_OK;
    case 500u:
        *slot = FI_SCHED_WORK_500MS;
        return RM_OK;
    default:
        return RM_ERR_PARAM;
    }
}

void fi_scheduler_init(fi_scheduler_t *sched, const fi_hal_t *hal)
{
    if (sched == NULL) {
        return;
    }
    memset(sched, 0, sizeof(*sched));
    sched->hal = hal;
    rm_stimer_mgr_init(&sched->timers);
}

rm_err_t fi_scheduler_register(fi_scheduler_t *sched, uint32_t period_ms,
                               fi_work_fn fn, void *ctx)
{
    size_t slot;

    if ((sched == NULL) || (fn == NULL)) {
        return RM_ERR_PARAM;
    }
    if (slot_for_period(period_ms, &slot) != RM_OK) {
        return RM_ERR_PARAM;
    }

    sched->work[slot].period_ms = period_ms;
    sched->work[slot].fn = fn;
    sched->work[slot].ctx = ctx;
    sched->work[slot].registered = true;
    sched->work[slot].last_ms = sched->last_poll_ms;
    return RM_OK;
}

rm_err_t fi_scheduler_poll(fi_scheduler_t *sched, uint32_t now_ms)
{
    size_t i;
    uint32_t elapsed;

    if (sched == NULL) {
        return RM_ERR_PARAM;
    }

    if (!sched->started) {
        sched->started = true;
        sched->last_poll_ms = now_ms;
        for (i = 0u; i < FI_SCHED_WORK_COUNT; ++i) {
            sched->work[i].last_ms = now_ms;
        }
        return RM_OK;
    }

    elapsed = now_ms - sched->last_poll_ms;
    sched->last_poll_ms = now_ms;

    if (elapsed != 0u) {
        rm_stimer_tick(&sched->timers, elapsed);
        if (sched->tick_hook != NULL) {
            sched->tick_hook(sched->tick_ctx, elapsed);
        }
    }

    for (i = 0u; i < FI_SCHED_WORK_COUNT; ++i) {
        fi_work_item_t *item = &sched->work[i];
        if (!item->registered) {
            continue;
        }
        if ((uint32_t)(now_ms - item->last_ms) >= item->period_ms) {
            uint32_t periods = (now_ms - item->last_ms) / item->period_ms;
            item->last_ms += periods * item->period_ms;
            item->fn(item->ctx);
        }
    }
    return RM_OK;
}

void fi_scheduler_set_tick_hook(fi_scheduler_t *sched, fi_sched_tick_fn hook,
                                void *ctx)
{
    if (sched == NULL) {
        return;
    }
    sched->tick_hook = hook;
    sched->tick_ctx = ctx;
}

rm_stimer_mgr_t *fi_scheduler_timers(fi_scheduler_t *sched)
{
    if (sched == NULL) {
        return NULL;
    }
    return &sched->timers;
}
