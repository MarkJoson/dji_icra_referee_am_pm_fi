#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rm/proto/a5.h"
#include "rm/proto/frame.h"
#include "rm/proto/rx.h"
#include "rm/proto/wire.h"

static uint32_t rng = 0x12345678u;
static uint32_t rnd(void)
{
    rng = rng * 1664525u + 1013904223u;
    return rng;
}

static int failures;

static int check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        failures++;
        return 0;
    }
    return 0;
}

static void rx_cb(void *ctx, const rm_frame_t *frame)
{
    (void)ctx;
    (void)frame;
}

int main(void)
{
    uint8_t buf[RM_PROTO_MAX_WIRE_LEN + 64u];
    rm_proto_rx_t rx;
    rm_frame_t frame;
    rm_a5_frame_t a5;
    size_t i;
    size_t consumed;

    (void)rm_proto_rx_init(&rx, &rm_wire_am, rx_cb, NULL);

    for (i = 0u; i < 200000u; ++i) {
        size_t len = (size_t)(rnd() % (uint32_t)sizeof(buf));
        size_t j;

        for (j = 0u; j < len; ++j) {
            buf[j] = (uint8_t)rnd();
        }
        /* Occasionally plant a valid-looking header to exercise deep paths. */
        if ((len > 3u) && ((i % 7u) == 0u)) {
            buf[0] = 0x5Au;
            buf[1] = (uint8_t)(rnd() & 0xFFu);
            buf[2] = (uint8_t)(rnd() & 0x0Fu);
        }
        (void)rm_frame_parse(&rm_wire_am, buf, len, &frame, &consumed);
        (void)rm_frame_unpack_a(&rm_wire_am, buf, len, &frame, &consumed);
        (void)rm_frame_unpack_b(&rm_wire_am, buf, len, &frame, &consumed);
        (void)rm_a5_unpack(buf, len, &a5, &consumed);
        (void)rm_proto_rx_feed(&rx, buf, len);
    }

    check(1, "fuzz completed");
    printf("proto fuzz: %s (%d failures)\n", failures == 0 ? "PASS" : "FAIL",
           failures);
    return failures == 0 ? 0 : 1;
}
