#ifndef FI_REPORT_H
#define FI_REPORT_H

#include <stddef.h>
#include <stdint.h>

#include "fi/fi_uid_queue.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FI_REPORT_UID_CMD 0x1600u
#define FI_REPORT_HEARTBEAT_CMD 0x1500u
#define FI_REPORT_UID_PERIOD_MS 100u
#define FI_REPORT_HEARTBEAT_PERIOD_MS 500u
#define FI_REPORT_FLAGS_XTEA 0x02u

/*
 * The common protocol layer owns B-frame packing.  The reporter hands the
 * transport the command id, B-frame flags and payload; flags==2 asks for
 * XTEA-CBC, matching the reference 0x1600/0x33 behaviour.
 */
typedef rm_err_t (*fi_report_send_fn)(void *ctx, uint16_t cmd, uint8_t flags,
                                      const uint8_t *payload, size_t len);

typedef struct {
    fi_uid_queue_t *queue;
    fi_report_send_fn send;
    void *send_ctx;
} fi_reporter_t;

void fi_report_init(fi_reporter_t *reporter, fi_uid_queue_t *queue,
                    fi_report_send_fn send, void *send_ctx);

/* 0x1600, caller-supplied B-frame flags (descriptor +3), 8-byte UID. */
rm_err_t fi_report_send_uid(fi_reporter_t *reporter,
                            const uint8_t uid[FI_UID_LEN], uint8_t flags);

/* Drains up to max queued UIDs at the 100 ms tick. */
rm_err_t fi_report_drain(fi_reporter_t *reporter, size_t max, uint8_t flags);

/* 0x1500, one-byte zero heartbeat (500 ms tick). */
rm_err_t fi_report_heartbeat(fi_reporter_t *reporter);

#ifdef __cplusplus
}
#endif

#endif /* FI_REPORT_H */
