#ifndef FI_TX_QUEUE_H
#define FI_TX_QUEUE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fi/fi_rfid.h"
#include "rm/proto/wire.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FI_TX_QUEUE_SLOTS 2u
#define FI_TX_QUEUE_RETRY_LIMIT 3u

/* Sends one <=8-byte CAN fragment.  RM_ERR_BUSY keeps the fragment queued. */
typedef rm_err_t (*fi_tx_send_fn)(void *ctx, uint32_t can_id,
                                  const uint8_t *data, uint8_t len);
/* Called when a 0x1600 record frame is dropped after a permanent fragment
 * error, so the caller can put the UID back on the report queue. */
typedef void (*fi_tx_failed_fn)(void *ctx, const uint8_t uid[FI_RFID_UID_LEN]);

typedef struct fi_tx_slot {
    uint8_t wire[RM_PROTO_MAX_WIRE_LEN];
    size_t len;
    size_t off;
    uint32_t can_id;
    uint8_t retry;
    bool is_uid;
    uint8_t uid[FI_RFID_UID_LEN];
} fi_tx_slot_t;

typedef struct fi_tx_queue {
    fi_tx_slot_t slot[FI_TX_QUEUE_SLOTS];
    uint8_t head;
    uint8_t count;
    fi_tx_send_fn send;
    fi_tx_failed_fn failed;
    void *ctx;
    rm_err_t last_error;
    uint32_t failed_frames;
    rm_err_t slot_result[FI_TX_QUEUE_SLOTS];
} fi_tx_queue_t;

void fi_tx_queue_init(fi_tx_queue_t *q, fi_tx_send_fn send,
                      fi_tx_failed_fn failed, void *ctx);
bool fi_tx_queue_full(const fi_tx_queue_t *q);
/* Reserve the next wire buffer (NULL when both slots are draining), pack in
 * place, then commit it.  A pack failure simply leaves the slot uncommitted. */
fi_tx_slot_t *fi_tx_queue_claim(fi_tx_queue_t *q);
/* Returns the permanent fragment error when this commit's frame was dropped;
 * a queued frame that is merely waiting for a mailbox returns RM_OK. */
rm_err_t fi_tx_queue_commit(fi_tx_queue_t *q, size_t len, uint32_t can_id,
                            bool is_uid,
                            const uint8_t uid[FI_RFID_UID_LEN]);
/* Copies the complete wire frame and starts draining.  is_uid marks a 0x1600
 * record whose UID is reported to the failure callback if it cannot be sent. */
rm_err_t fi_tx_queue_push(fi_tx_queue_t *q, uint32_t can_id,
                          const uint8_t *wire, size_t len, bool is_uid,
                          const uint8_t uid[FI_RFID_UID_LEN]);
void fi_tx_queue_flush(fi_tx_queue_t *q);
rm_err_t fi_tx_queue_last_error(const fi_tx_queue_t *q);

#ifdef __cplusplus
}
#endif

#endif /* FI_TX_QUEUE_H */
