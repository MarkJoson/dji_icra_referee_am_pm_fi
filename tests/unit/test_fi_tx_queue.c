#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fi/fi_tx_queue.h"

static int failures;

static void check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        ++failures;
    }
}

typedef struct mock_tx {
    uint8_t wire[128];
    size_t len;
    unsigned calls;
    unsigned busy_left;
    unsigned fail_left;
    rm_err_t fail_err;
    bool fail_forever;
    uint32_t last_id;
    uint8_t failed_uid[FI_RFID_UID_LEN];
    unsigned failed_count;
} mock_tx_t;

static rm_err_t mock_send(void *ctx, uint32_t can_id, const uint8_t *data,
                          uint8_t len)
{
    mock_tx_t *m = (mock_tx_t *)ctx;

    if (m->busy_left != 0u) {
        --m->busy_left;
        return RM_ERR_BUSY;
    }
    if (m->fail_forever || (m->fail_left != 0u)) {
        if (!m->fail_forever) {
            --m->fail_left;
        }
        return m->fail_err;
    }
    if ((m->len + len) <= sizeof(m->wire)) {
        memcpy(&m->wire[m->len], data, len);
        m->len += len;
    }
    m->last_id = can_id;
    ++m->calls;
    return RM_OK;
}

static void mock_failed(void *ctx, const uint8_t uid[FI_RFID_UID_LEN])
{
    mock_tx_t *m = (mock_tx_t *)ctx;

    memcpy(m->failed_uid, uid, FI_RFID_UID_LEN);
    ++m->failed_count;
}

static void test_fragment_success(void)
{
    mock_tx_t mock;
    fi_tx_queue_t q;
    uint8_t frame[24];
    unsigned i;

    memset(&mock, 0, sizeof(mock));
    for (i = 0u; i < sizeof(frame); ++i) {
        frame[i] = (uint8_t)(0xA0u + i);
    }
    fi_tx_queue_init(&q, mock_send, mock_failed, &mock);
    check(fi_tx_queue_push(&q, 0x221u, frame, sizeof(frame), false, NULL) ==
              RM_OK,
          "fragment push");
    check(mock.calls == 3u, "fragment split into three");
    check(mock.len == sizeof(frame) &&
              memcmp(mock.wire, frame, sizeof(frame)) == 0,
          "fragment bytes in order");
    check(mock.last_id == 0x221u, "fragment CAN id");
    check(fi_tx_queue_last_error(&q) == RM_OK, "fragment no error");
}

static void test_busy_and_order(void)
{
    mock_tx_t mock;
    fi_tx_queue_t q;
    uint8_t a[8] = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u};
    uint8_t b[8] = {9u, 10u, 11u, 12u, 13u, 14u, 15u, 16u};

    memset(&mock, 0, sizeof(mock));
    mock.busy_left = 1u;
    fi_tx_queue_init(&q, mock_send, mock_failed, &mock);
    check(fi_tx_queue_push(&q, 0x221u, a, sizeof(a), false, NULL) == RM_OK,
          "busy push A");
    check(mock.calls == 0u, "busy keeps A queued");
    check(fi_tx_queue_push(&q, 0x222u, b, sizeof(b), false, NULL) == RM_OK,
          "busy push B");
    check(mock.calls == 2u, "busy drains A then B");
    check(mock.len == 16u && memcmp(mock.wire, a, 8u) == 0 &&
              memcmp(&mock.wire[8], b, 8u) == 0,
          "busy preserves order");
}

static void test_transient_retry(void)
{
    mock_tx_t mock;
    fi_tx_queue_t q;
    uint8_t frame[16];
    unsigned i;

    memset(&mock, 0, sizeof(mock));
    for (i = 0u; i < sizeof(frame); ++i) {
        frame[i] = (uint8_t)i;
    }
    mock.fail_left = 2u;
    mock.fail_err = RM_ERR_IO;
    fi_tx_queue_init(&q, mock_send, mock_failed, &mock);
    check(fi_tx_queue_push(&q, 0x221u, frame, sizeof(frame), false, NULL) ==
              RM_OK,
          "retry push");
    fi_tx_queue_flush(&q); /* second attempt fails */
    fi_tx_queue_flush(&q); /* third attempt completes both fragments */
    check(mock.len == sizeof(frame) &&
              memcmp(mock.wire, frame, sizeof(frame)) == 0,
          "retry completes whole frame");
    check(mock.failed_count == 0u, "retry does not drop record");
}

static void test_permanent_error_requeues(void)
{
    mock_tx_t mock;
    fi_tx_queue_t q;
    uint8_t uid[FI_RFID_UID_LEN] = {0x31u, 0x32u, 0x33u, 0x34u,
                                    0x35u, 0x36u, 0x37u, 0x38u};
    uint8_t good[8] = {0x41u, 0x42u, 0x43u, 0x44u,
                       0x45u, 0x46u, 0x47u, 0x48u};

    memset(&mock, 0, sizeof(mock));
    mock.fail_forever = true;
    mock.fail_err = RM_ERR_IO;
    fi_tx_queue_init(&q, mock_send, mock_failed, &mock);
    check(fi_tx_queue_push(&q, 0x221u, uid, sizeof(uid), true, uid) ==
              RM_ERR_IO,
          "permanent push reports error");
    check(mock.failed_count == 1u, "permanent reports failed UID");
    check(memcmp(mock.failed_uid, uid, FI_RFID_UID_LEN) == 0,
          "permanent failed UID content");
    check(fi_tx_queue_full(&q) == false, "permanent slot released");
    check(fi_tx_queue_last_error(&q) == RM_ERR_IO, "permanent error visible");

    mock.fail_forever = false;
    mock.fail_err = RM_OK;
    check(fi_tx_queue_push(&q, 0x221u, good, sizeof(good), false, NULL) ==
              RM_OK,
          "permanent recovery push");
    check(mock.len == sizeof(good) && memcmp(mock.wire, good, sizeof(good)) == 0,
          "permanent recovery sends");
}

/* An older queued frame's permanent failure must not make the newer frame's
 * successful commit look failed (which would keep the newer record queued). */
static void test_older_failure_does_not_block_newer(void)
{
    mock_tx_t mock;
    fi_tx_queue_t q;
    uint8_t a[8] = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u};
    uint8_t b[8] = {9u, 10u, 11u, 12u, 13u, 14u, 15u, 16u};

    memset(&mock, 0, sizeof(mock));
    mock.busy_left = 1u; /* A stays queued */
    fi_tx_queue_init(&q, mock_send, mock_failed, &mock);
    check(fi_tx_queue_push(&q, 0x221u, a, sizeof(a), false, NULL) == RM_OK,
          "older busy push");
    mock.fail_left = FI_TX_QUEUE_RETRY_LIMIT;
    mock.fail_err = RM_ERR_IO;
    check(fi_tx_queue_push(&q, 0x222u, b, sizeof(b), false, NULL) == RM_OK,
          "newer push survives older failure");
    check(q.failed_frames == 1u, "older frame counted failed");
    check(mock.len == sizeof(b) && memcmp(mock.wire, b, sizeof(b)) == 0,
          "newer frame sent");
}

static void test_full_queue(void)
{
    mock_tx_t mock;
    fi_tx_queue_t q;
    uint8_t frame[8] = {0u};

    memset(&mock, 0, sizeof(mock));
    mock.busy_left = 100u;
    fi_tx_queue_init(&q, mock_send, mock_failed, &mock);
    check(fi_tx_queue_push(&q, 0x221u, frame, sizeof(frame), false, NULL) ==
              RM_OK,
          "full push one");
    check(fi_tx_queue_push(&q, 0x221u, frame, sizeof(frame), false, NULL) ==
              RM_OK,
          "full push two");
    check(fi_tx_queue_full(&q), "queue reports full");
    check(fi_tx_queue_push(&q, 0x221u, frame, sizeof(frame), false, NULL) ==
              RM_ERR_BUSY,
          "full push rejected");
}

int main(void)
{
    test_fragment_success();
    test_busy_and_order();
    test_transient_retry();
    test_permanent_error_requeues();
    test_older_failure_does_not_block_newer();
    test_full_queue();

    printf("fi_tx_queue: %s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
