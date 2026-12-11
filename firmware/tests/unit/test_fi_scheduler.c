#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fi/fi_scheduler.h"

static int failures;

static void check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        ++failures;
    }
}

static unsigned count_10;
static unsigned count_100;
static unsigned count_500;
static unsigned count_timer;
static uint32_t hook_total;

static void work_10(void *ctx)
{
    (void)ctx;
    count_10++;
}

static void work_100(void *ctx)
{
    (void)ctx;
    count_100++;
}

static void work_500(void *ctx)
{
    (void)ctx;
    count_500++;
}

static void timer_cb(void *ctx)
{
    (void)ctx;
    count_timer++;
}

static void hook(void *ctx, uint32_t elapsed_ms)
{
    (void)ctx;
    hook_total += elapsed_ms;
}

int main(void)
{
    fi_scheduler_t sched;
    int handle;

    fi_scheduler_init(&sched, NULL);
    check(fi_scheduler_register(&sched, 11u, work_10, NULL) == RM_ERR_PARAM,
          "invalid period rejected");
    check(fi_scheduler_register(&sched, 10u, NULL, NULL) == RM_ERR_PARAM,
          "null callback rejected");
    check(fi_scheduler_register(&sched, 10u, work_10, NULL) == RM_OK,
          "register 10 ms");
    check(fi_scheduler_register(&sched, 100u, work_100, NULL) == RM_OK,
          "register 100 ms");
    check(fi_scheduler_register(&sched, 500u, work_500, NULL) == RM_OK,
          "register 500 ms");
    fi_scheduler_set_tick_hook(&sched, hook, NULL);

    check(fi_scheduler_poll(&sched, 0u) == RM_OK, "first poll starts");
    check(count_10 == 0u && count_100 == 0u && count_500 == 0u,
          "nothing fires at start");

    check(fi_scheduler_poll(&sched, 5u) == RM_OK, "poll 5 ms");
    check(count_10 == 0u, "10 ms not due at 5 ms");

    check(fi_scheduler_poll(&sched, 10u) == RM_OK, "poll 10 ms");
    check(count_10 == 1u, "10 ms fired");
    check(count_100 == 0u && count_500 == 0u, "slow items not due");

    check(fi_scheduler_poll(&sched, 100u) == RM_OK, "poll 100 ms");
    check(count_10 == 2u, "10 ms coalesced");
    check(count_100 == 1u, "100 ms fired");
    check(count_500 == 0u, "500 ms not due");

    check(fi_scheduler_poll(&sched, 500u) == RM_OK, "poll 500 ms");
    check(count_10 == 3u, "10 ms fired at 500");
    check(count_100 == 2u, "100 ms fired at 500");
    check(count_500 == 1u, "500 ms fired");
    check(hook_total == 500u, "soft-timer hook elapsed");

    handle = rm_stimer_start(fi_scheduler_timers(&sched), 50u, false,
                             timer_cb, NULL);
    check(handle >= 0, "soft timer started");
    check(fi_scheduler_poll(&sched, 549u) == RM_OK, "poll 549");
    check(count_timer == 0u, "50 ms timer not due at 49 ms");
    check(fi_scheduler_poll(&sched, 550u) == RM_OK, "poll 550");
    check(count_timer == 1u, "50 ms timer fired");

    printf("fi_scheduler: %s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
