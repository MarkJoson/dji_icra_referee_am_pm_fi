#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rm/core/event.h"
#include "rm/core/mempool.h"
#include "rm/core/ringbuf.h"
#include "rm/core/stimer.h"

static int check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
    }
    return cond ? 0 : 1;
}

static void timer_cb(void *ctx)
{
    int *count = (int *)ctx;
    (*count)++;
}

static void event_cb(rm_event_id_t id, const void *payload, size_t len,
                     void *ctx)
{
    int *count = (int *)ctx;
    (void)id;
    (void)payload;
    (void)len;
    (*count)++;
}

int main(void)
{
    uint8_t storage[8];
    rm_ringbuf_t rb;
    uint8_t in[10];
    uint8_t out[10];
    uint8_t arena[512];
    rm_mempool_t mp;
    void *a;
    void *b;
    void *c;
    rm_event_bus_t bus;
    int event_count = 0;
    int handle;
    int tcount = 0;
    rm_stimer_mgr_t mgr;
    int th;
    int fails = 0;
    size_t i;

    for (i = 0u; i < sizeof(in); ++i) {
        in[i] = (uint8_t)i;
    }
    rm_ringbuf_init(&rb, storage, sizeof(storage));
    fails += check(rm_ringbuf_write(&rb, in, 6u) == 6u, "ring write 6");
    fails += check(rm_ringbuf_count(&rb) == 6u, "ring count 6");
    fails += check(rm_ringbuf_read(&rb, out, 4u) == 4u, "ring read 4");
    fails += check(memcmp(out, in, 4u) == 0, "ring data 4");
    fails += check(rm_ringbuf_write(&rb, &in[6], 4u) == 4u, "ring wrap write");
    fails += check(rm_ringbuf_count(&rb) == 6u, "ring count 6 wrap");
    fails += check(rm_ringbuf_read(&rb, out, 6u) == 6u, "ring wrap read");
    fails += check(out[0] == in[4] && out[1] == in[5] && out[2] == in[6],
                   "ring wrap data");
    fails += check(rm_ringbuf_write(&rb, in, sizeof(storage)) ==
                       sizeof(storage),
                   "ring exact full");
    fails += check(rm_ringbuf_full(&rb) && rm_ringbuf_count(&rb) == 8u,
                   "ring full state");
    fails += check(rm_ringbuf_read(&rb, out, sizeof(storage)) ==
                       sizeof(storage),
                   "ring full read");
    fails += check(rm_ringbuf_empty(&rb), "ring empty after full read");

    fails += check(rm_mempool_init(&mp, arena, sizeof(arena)) == RM_OK,
                   "mp init");
    a = rm_mempool_alloc(&mp, 32u);
    b = rm_mempool_alloc(&mp, 64u);
    c = rm_mempool_alloc(&mp, 16u);
    fails += check((a != NULL) && (b != NULL) && (c != NULL), "mp alloc");
    fails += check(rm_mempool_used(&mp) >= 112u, "mp used");
    rm_mempool_free(&mp, b);
    rm_mempool_free(&mp, a);
    fails += check(rm_mempool_max_free(&mp) >= 96u, "mp coalesce");
    rm_mempool_free(&mp, c);
    fails += check(rm_mempool_used(&mp) == 0u, "mp empty");

    rm_event_bus_init(&bus);
    handle = rm_event_subscribe(&bus, 0x1234u, event_cb, &event_count);
    fails += check(handle >= 0, "event subscribe");
    fails += check(rm_event_publish(&bus, 0x1234u, "x", 1u) == 1u,
                   "event publish");
    fails += check(rm_event_publish(&bus, 0x9999u, "x", 1u) == 0u,
                   "event filter");
    fails += check(rm_event_dispatch(&bus) == 1u, "event dispatch");
    fails += check(event_count == 1, "event callback");
    rm_event_unsubscribe(&bus, handle);

    rm_stimer_mgr_init(&mgr);
    th = rm_stimer_start(&mgr, 10u, true, timer_cb, &tcount);
    fails += check(th >= 0, "stimer start");
    rm_stimer_tick(&mgr, 9u);
    fails += check(tcount == 0, "stimer not yet");
    rm_stimer_tick(&mgr, 1u);
    fails += check(tcount == 1, "stimer fire");
    rm_stimer_tick(&mgr, 10u);
    fails += check(tcount == 2, "stimer periodic");
    fails += check(rm_stimer_stop(&mgr, th) == RM_OK, "stimer stop");

    printf("core: %s\n", fails == 0 ? "PASS" : "FAIL");
    return fails == 0 ? 0 : 1;
}
