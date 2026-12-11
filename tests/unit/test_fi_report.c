#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fi/fi_report.h"
#include "fi/fi_uid_queue.h"

static int failures;

static void check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        ++failures;
    }
}

typedef struct {
    unsigned count;
    uint16_t cmd;
    uint8_t flags;
    size_t len;
    uint8_t payload[16];
} sent_t;

static rm_err_t send_cb(void *ctx, uint16_t cmd, uint8_t flags,
                        const uint8_t *payload, size_t len)
{
    sent_t *s = (sent_t *)ctx;

    if (len > sizeof(s->payload)) {
        return RM_ERR_LEN;
    }
    s->count++;
    s->cmd = cmd;
    s->flags = flags;
    s->len = len;
    memcpy(s->payload, payload, len);
    return RM_OK;
}

int main(void)
{
    fi_uid_queue_t queue;
    fi_reporter_t reporter;
    sent_t sent;
    uint8_t uid1[FI_UID_LEN] = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u};
    uint8_t uid2[FI_UID_LEN] = {9u, 10u, 11u, 12u, 13u, 14u, 15u, 16u};

    memset(&sent, 0, sizeof(sent));
    fi_uid_queue_init(&queue);
    fi_report_init(&reporter, &queue, send_cb, &sent);

    check(fi_report_drain(&reporter, 4u, FI_REPORT_FLAGS_XTEA) == RM_OK, "drain empty");
    check(sent.count == 0u, "nothing sent from empty queue");

    check(fi_uid_queue_add(&queue, uid1) == FI_UID_ADDED, "queue uid1");
    check(fi_uid_queue_add(&queue, uid2) == FI_UID_ADDED, "queue uid2");

    check(fi_report_drain(&reporter, 1u, FI_REPORT_FLAGS_XTEA) == RM_OK, "drain one");
    check(sent.count == 1u, "one report");
    check(sent.cmd == FI_REPORT_UID_CMD, "0x1600 command");
    check(sent.flags == FI_REPORT_FLAGS_XTEA, "XTEA flags");
    check(sent.len == FI_UID_LEN, "UID payload length");
    check(memcmp(sent.payload, uid1, FI_UID_LEN) == 0, "first UID payload");
    check(fi_uid_queue_count(&queue) == 1u, "one UID left");

    check(fi_report_drain(&reporter, 4u, 0x07u) == RM_OK,
          "drain with descriptor flags");
    check(sent.count == 2u, "second report");
    check(sent.flags == 0x07u, "0x1600 uses descriptor flags");
    check(memcmp(sent.payload, uid2, FI_UID_LEN) == 0, "second UID payload");

    check(fi_report_heartbeat(&reporter) == RM_OK, "heartbeat");
    check(sent.count == 3u, "heartbeat sent");
    check(sent.cmd == FI_REPORT_HEARTBEAT_CMD, "0x1500 command");
    check(sent.flags == 0u, "heartbeat flags clear");
    check(sent.len == 1u, "heartbeat one byte");
    check(sent.payload[0] == 0u, "heartbeat zero payload");

    printf("fi_report: %s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
