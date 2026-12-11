#ifndef FI_SCHEDULER_H
#define FI_SCHEDULER_H

#include <stdbool.h>
#include <stdint.h>

#include "fi/fi_hal.h"
#include "rm/core/stimer.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FI_SCHED_WORK_10MS 0u
#define FI_SCHED_WORK_100MS 1u
#define FI_SCHED_WORK_500MS 2u
#define FI_SCHED_WORK_COUNT 3u

typedef void (*fi_work_fn)(void *ctx);

typedef struct {
    uint32_t period_ms;
    uint32_t last_ms;
    bool registered;
    fi_work_fn fn;
    void *ctx;
} fi_work_item_t;

/* Soft-timer hook, invoked on every poll with the elapsed milliseconds. */
typedef void (*fi_sched_tick_fn)(void *ctx, uint32_t elapsed_ms);

typedef struct {
    const fi_hal_t *hal;
    fi_work_item_t work[FI_SCHED_WORK_COUNT];
    rm_stimer_mgr_t timers;
    fi_sched_tick_fn tick_hook;
    void *tick_ctx;
    uint32_t last_poll_ms;
    bool started;
} fi_scheduler_t;

void fi_scheduler_init(fi_scheduler_t *sched, const fi_hal_t *hal);

/* period_ms must be 10, 100 or 500. */
rm_err_t fi_scheduler_register(fi_scheduler_t *sched, uint32_t period_ms,
                               fi_work_fn fn, void *ctx);

/* Drives work items and the 1 ms soft-timer hook.  Work items coalesce:
 * a late poll runs each due callback at most once. */
rm_err_t fi_scheduler_poll(fi_scheduler_t *sched, uint32_t now_ms);

void fi_scheduler_set_tick_hook(fi_scheduler_t *sched, fi_sched_tick_fn hook,
                                void *ctx);

/* Soft timers (e.g. the RFID 1000 ms re-init) can be hosted here. */
rm_stimer_mgr_t *fi_scheduler_timers(fi_scheduler_t *sched);

#ifdef __cplusplus
}
#endif

#endif /* FI_SCHEDULER_H */
