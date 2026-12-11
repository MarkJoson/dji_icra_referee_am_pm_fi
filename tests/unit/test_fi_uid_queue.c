#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fi/fi_uid_queue.h"

static int failures;

static void check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        ++failures;
    }
}

int main(void)
{
    fi_uid_queue_t queue;
    uint8_t uid[FI_UID_LEN];
    uint8_t out[FI_UID_LEN];
    uint8_t i;
    uint8_t j;

    fi_uid_queue_init(&queue);
    check(fi_uid_queue_empty(&queue), "new queue empty");
    check(fi_uid_queue_count(&queue) == 0u, "new queue count");
    check(!fi_uid_queue_pop(&queue, out), "pop empty fails");

    for (i = 0u; i < FI_UID_QUEUE_DEPTH; ++i) {
        memset(uid, 0, sizeof(uid));
        uid[0] = (uint8_t)(0xA0u + i);
        uid[7] = i;
        check(fi_uid_queue_add(&queue, uid) == FI_UID_ADDED,
              "12 unique UIDs accepted");
    }
    check(fi_uid_queue_count(&queue) == FI_UID_QUEUE_DEPTH, "queue full count");

    memset(uid, 0, sizeof(uid));
    uid[0] = 0xB5u;
    check(fi_uid_queue_add(&queue, uid) == FI_UID_FULL, "13th UID rejected");

    for (j = 0u; j < FI_UID_QUEUE_DEPTH; ++j) {
        memset(uid, 0, sizeof(uid));
        uid[0] = (uint8_t)(0xA0u + j);
        uid[7] = j;
        check(fi_uid_queue_add(&queue, uid) == FI_UID_DUPLICATE,
              "duplicate rejected");
    }
    check(fi_uid_queue_count(&queue) == FI_UID_QUEUE_DEPTH,
          "duplicates did not grow queue");

    for (i = 0u; i < FI_UID_QUEUE_DEPTH; ++i) {
        check(fi_uid_queue_pop(&queue, out), "pop non-empty");
        check(out[0] == (uint8_t)(0xA0u + i), "FIFO order");
        check(out[7] == i, "payload preserved");
    }
    check(fi_uid_queue_empty(&queue), "queue drained");
    check(!fi_uid_queue_pop(&queue, out), "pop after drain fails");

    /* Popped slots must be reusable. */
    memset(uid, 0x5A, sizeof(uid));
    check(fi_uid_queue_add(&queue, uid) == FI_UID_ADDED, "slot reusable");
    check(fi_uid_queue_count(&queue) == 1u, "count after reuse");

    /* A UID that is scanned again after its report must queue behind the UID
     * that stayed pending: with two cards present, the 10 ms scan re-adds the
     * just-reported card and must not starve the other one. */
    fi_uid_queue_clear(&queue);
    memset(uid, 0, sizeof(uid));
    uid[0] = 0x11u;
    check(fi_uid_queue_add(&queue, uid) == FI_UID_ADDED, "fair first card");
    memset(uid, 0, sizeof(uid));
    uid[0] = 0x22u;
    check(fi_uid_queue_add(&queue, uid) == FI_UID_ADDED, "fair second card");
    check(fi_uid_queue_pop(&queue, out) && (out[0] == 0x11u),
          "fair first report");
    memset(uid, 0, sizeof(uid));
    uid[0] = 0x11u;
    check(fi_uid_queue_add(&queue, uid) == FI_UID_ADDED, "fair rescan");
    check(fi_uid_queue_pop(&queue, out) && (out[0] == 0x22u),
          "pending card reported before rescan");
    check(fi_uid_queue_pop(&queue, out) && (out[0] == 0x11u),
          "rescan reported after pending card");
    fi_uid_queue_clear(&queue);
    check(fi_uid_queue_empty(&queue), "clear empties");

    printf("fi_uid_queue: %s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
