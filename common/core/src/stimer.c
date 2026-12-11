#include "rm/core/stimer.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

void rm_stimer_mgr_init(rm_stimer_mgr_t *mgr)
{
    memset(mgr, 0, sizeof(*mgr));
}

int rm_stimer_start(rm_stimer_mgr_t *mgr, uint32_t period_ms, bool periodic,
                    rm_stimer_cb_t cb, void *ctx)
{
    size_t i;

    if ((mgr == NULL) || (cb == NULL) || (period_ms == 0u)) {
        return (int)RM_ERR_PARAM;
    }
    for (i = 0u; i < RM_STIMER_MAX; ++i) {
        if (!mgr->timers[i].active) {
            rm_stimer_t *t = &mgr->timers[i];
            t->active = true;
            t->periodic = periodic;
            t->period_ms = period_ms;
            t->remain_ms = period_ms;
            t->cb = cb;
            t->ctx = ctx;
            return (int)i;
        }
    }
    return (int)RM_ERR_NOMEM;
}

rm_err_t rm_stimer_stop(rm_stimer_mgr_t *mgr, int handle)
{
    if ((mgr == NULL) || (handle < 0) || ((size_t)handle >= RM_STIMER_MAX)) {
        return RM_ERR_PARAM;
    }
    if (!mgr->timers[handle].active) {
        return RM_ERR_STATE;
    }
    mgr->timers[handle].active = false;
    return RM_OK;
}

rm_err_t rm_stimer_restart(rm_stimer_mgr_t *mgr, int handle,
                           uint32_t period_ms)
{
    if ((mgr == NULL) || (handle < 0) || ((size_t)handle >= RM_STIMER_MAX) ||
        (period_ms == 0u)) {
        return RM_ERR_PARAM;
    }
    if (!mgr->timers[handle].active) {
        return RM_ERR_STATE;
    }
    mgr->timers[handle].period_ms = period_ms;
    mgr->timers[handle].remain_ms = period_ms;
    return RM_OK;
}

bool rm_stimer_active(const rm_stimer_mgr_t *mgr, int handle)
{
    if ((mgr == NULL) || (handle < 0) || ((size_t)handle >= RM_STIMER_MAX)) {
        return false;
    }
    return mgr->timers[handle].active;
}

void rm_stimer_tick(rm_stimer_mgr_t *mgr, uint32_t elapsed_ms)
{
    size_t i;

    if ((mgr == NULL) || (elapsed_ms == 0u)) {
        return;
    }
    for (i = 0u; i < RM_STIMER_MAX; ++i) {
        rm_stimer_t *t = &mgr->timers[i];
        rm_stimer_cb_t cb;
        void *ctx;

        if (!t->active) {
            continue;
        }
        if (elapsed_ms < t->remain_ms) {
            t->remain_ms -= elapsed_ms;
            continue;
        }

        cb = t->cb;
        ctx = t->ctx;
        if (t->periodic && (t->period_ms != 0u)) {
            uint32_t over = elapsed_ms - t->remain_ms;
            uint32_t rem = t->period_ms - (over % t->period_ms);
            t->remain_ms = (rem == 0u) ? t->period_ms : rem;
        } else {
            t->active = false;
        }
        if (cb != NULL) {
            cb(ctx);
        }
    }
}
