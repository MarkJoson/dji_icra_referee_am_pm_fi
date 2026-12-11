#include "fi/fi_tx_queue.h"

#include <string.h>

void fi_tx_queue_init(fi_tx_queue_t *q, fi_tx_send_fn send,
                      fi_tx_failed_fn failed, void *ctx)
{
    if (q == NULL) {
        return;
    }
    memset(q, 0, sizeof(*q));
    q->send = send;
    q->failed = failed;
    q->ctx = ctx;
}

bool fi_tx_queue_full(const fi_tx_queue_t *q)
{
    return (q == NULL) || (q->count >= FI_TX_QUEUE_SLOTS);
}

fi_tx_slot_t *fi_tx_queue_claim(fi_tx_queue_t *q)
{
    fi_tx_slot_t *slot;

    if ((q == NULL) || (q->count >= FI_TX_QUEUE_SLOTS)) {
        return NULL;
    }
    slot = &q->slot[(q->head + q->count) % FI_TX_QUEUE_SLOTS];
    memset(slot, 0, sizeof(*slot));
    q->slot_result[(q->head + q->count) % FI_TX_QUEUE_SLOTS] = RM_OK;
    return slot;
}

rm_err_t fi_tx_queue_commit(fi_tx_queue_t *q, size_t len, uint32_t can_id,
                            bool is_uid,
                            const uint8_t uid[FI_RFID_UID_LEN])
{
    fi_tx_slot_t *slot;
    size_t index;

    if ((q == NULL) || (len > (size_t)RM_PROTO_MAX_WIRE_LEN) ||
        (q->count >= FI_TX_QUEUE_SLOTS)) {
        return RM_ERR_PARAM;
    }
    index = (size_t)((q->head + q->count) % FI_TX_QUEUE_SLOTS);
    slot = &q->slot[index];
    slot->len = len;
    slot->can_id = can_id;
    slot->is_uid = is_uid;
    if (is_uid && (uid != NULL)) {
        memcpy(slot->uid, uid, FI_RFID_UID_LEN);
    }
    ++q->count;
    fi_tx_queue_flush(q);
    /* Only this frame's own drop is reported; an older frame that failed
     * during the same flush must not keep this record queued. */
    return q->slot_result[index];
}

rm_err_t fi_tx_queue_push(fi_tx_queue_t *q, uint32_t can_id,
                          const uint8_t *wire, size_t len, bool is_uid,
                          const uint8_t uid[FI_RFID_UID_LEN])
{
    fi_tx_slot_t *slot;

    if ((q == NULL) || ((wire == NULL) && (len != 0u)) ||
        (len > (size_t)RM_PROTO_MAX_WIRE_LEN)) {
        return RM_ERR_PARAM;
    }
    slot = fi_tx_queue_claim(q);
    if (slot == NULL) {
        return RM_ERR_BUSY;
    }
    if (len != 0u) {
        memcpy(slot->wire, wire, len);
    }
    return fi_tx_queue_commit(q, len, can_id, is_uid, uid);
}

void fi_tx_queue_flush(fi_tx_queue_t *q)
{
    if ((q == NULL) || (q->send == NULL)) {
        return;
    }
    while (q->count != 0u) {
        size_t index = q->head;
        fi_tx_slot_t *slot = &q->slot[index];

        while (slot->off < slot->len) {
            size_t chunk = slot->len - slot->off;
            rm_err_t err;

            if (chunk > 8u) {
                chunk = 8u;
            }
            err = q->send(q->ctx, slot->can_id, &slot->wire[slot->off],
                          (uint8_t)chunk);
            if (err == RM_ERR_BUSY) {
                return;
            }
            if (err != RM_OK) {
                q->last_error = err;
                if (++slot->retry < FI_TX_QUEUE_RETRY_LIMIT) {
                    continue; /* retry the same fragment immediately */
                }
                ++q->failed_frames;
                q->slot_result[index] = err;
                if (slot->is_uid && (q->failed != NULL)) {
                    q->failed(q->ctx, slot->uid);
                }
                break;
            }
            slot->retry = 0u;
            slot->off += chunk;
        }
        memset(slot, 0, sizeof(*slot));
        q->head = (uint8_t)((q->head + 1u) % FI_TX_QUEUE_SLOTS);
        --q->count;
    }
}

rm_err_t fi_tx_queue_last_error(const fi_tx_queue_t *q)
{
    return (q == NULL) ? RM_ERR_PARAM : q->last_error;
}
