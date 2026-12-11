#ifndef RM_CORE_STIMER_H
#define RM_CORE_STIMER_H

#include <stdbool.h>
#include <stdint.h>

#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RM_STIMER_MAX 20u

typedef void (*rm_stimer_cb_t)(void *ctx);

typedef struct {
    bool active;
    bool periodic;
    uint32_t period_ms;
    uint32_t remain_ms;
    rm_stimer_cb_t cb;
    void *ctx;
} rm_stimer_t;

typedef struct {
    rm_stimer_t timers[RM_STIMER_MAX];
} rm_stimer_mgr_t;

void rm_stimer_mgr_init(rm_stimer_mgr_t *mgr);
int rm_stimer_start(rm_stimer_mgr_t *mgr, uint32_t period_ms, bool periodic,
                    rm_stimer_cb_t cb, void *ctx);
rm_err_t rm_stimer_stop(rm_stimer_mgr_t *mgr, int handle);
rm_err_t rm_stimer_restart(rm_stimer_mgr_t *mgr, int handle,
                           uint32_t period_ms);
bool rm_stimer_active(const rm_stimer_mgr_t *mgr, int handle);
void rm_stimer_tick(rm_stimer_mgr_t *mgr, uint32_t elapsed_ms);

#ifdef __cplusplus
}
#endif

#endif /* RM_CORE_STIMER_H */
