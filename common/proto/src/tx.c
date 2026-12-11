#include "rm/proto/tx.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "rm/proto/frame.h"

rm_proto_err_t rm_proto_tx_init(rm_proto_tx_t *tx,
                                const rm_wire_profile_t *profile,
                                rm_msgpool_t *pool,
                                rm_transport_t *transport)
{
    if ((tx == NULL) || (profile == NULL) || (pool == NULL) ||
        (transport == NULL)) {
        return RM_PROTO_ERR_INVALID;
    }
    memset(tx, 0, sizeof(*tx));
    tx->profile = profile;
    tx->pool = pool;
    tx->transport = transport;
    return RM_PROTO_OK;
}

rm_proto_err_t rm_proto_tx_submit(rm_proto_tx_t *tx, const rm_frame_t *frame,
                                  uint32_t now_ms)
{
    rm_msg_t *msg = NULL;
    rm_frame_t local;
    uint8_t wire[RM_PROTO_MAX_WIRE_LEN];
    uint8_t *payload;
    size_t wire_len = 0u;
    rm_proto_err_t rc;
    rm_err_t trc;
    bool tagged;
    uint32_t token = 0u;

    if ((tx == NULL) || (frame == NULL) || (tx->profile == NULL) ||
        (tx->pool == NULL) || (tx->transport == NULL)) {
        return RM_PROTO_ERR_INVALID;
    }
    tagged = rm_transport_has_tokens(tx->transport);
    rc = rm_msgpool_alloc(tx->pool, frame->payload_len, &msg);
    if (rc != RM_PROTO_OK) {
        return rc;
    }
    if (msg == NULL) {
        return RM_PROTO_ERR_POOL_EMPTY;
    }

    if (frame->seq != 0u) {
        msg->seq = frame->seq;
    }
    msg->flags = frame->flags;
    msg->state = 0u;
    rm_msg_touch(msg, now_ms);
    payload = rm_msgpool_payload(tx->pool, msg);
    if ((frame->payload_len != 0u) && (payload != NULL)) {
        memcpy(payload, frame->payload, (size_t)frame->payload_len);
    }

    local = *frame;
    local.seq = msg->seq;
    if (frame->kind == RM_FRAME_KIND_A) {
        rc = rm_frame_pack_a(tx->profile, &local, wire, sizeof(wire),
                             &wire_len);
    } else {
        rc = rm_frame_pack_b(tx->profile, &local, wire, sizeof(wire),
                             &wire_len);
    }
    if ((rc != RM_PROTO_OK) && (rc != RM_PROTO_ERR_CRYPTO)) {
        rm_msgpool_free(tx->pool, msg);
        ++tx->failed;
        return rc;
    }
    if (rc == RM_PROTO_ERR_CRYPTO) {
        /* Vendor sends the plaintext frame with the crypto bits cleared. */
        ++tx->crypto_plain;
        if (wire_len == 0u) {
            rm_msgpool_free(tx->pool, msg);
            ++tx->failed;
            return RM_PROTO_ERR_CRYPTO_MODE;
        }
    }

    if (tagged) {
        token = ++tx->next_token;
        if (token == 0u) {
            token = ++tx->next_token; /* token 0 means "untagged" */
        }
    }
    trc = tagged ? rm_transport_send_tagged(tx->transport, wire, wire_len,
                                            token)
                 : rm_transport_send(tx->transport, wire, wire_len);
    if (trc != RM_OK) {
        rm_msgpool_free(tx->pool, msg);
        ++tx->failed;
        return RM_PROTO_ERR_POOL_EMPTY; /* vendor: 0x0F send failure */
    }

    msg->token = token;
    msg->next = NULL;
    if (tx->inflight == NULL) {
        tx->inflight = msg;
    } else {
        rm_msg_t *tail = tx->inflight;

        while (tail->next != NULL) {
            tail = tail->next;
        }
        tail->next = msg;
    }
    ++tx->inflight_count;
    ++tx->sent;
    return RM_PROTO_OK;
}

uint32_t rm_proto_tx_poll(rm_proto_tx_t *tx, uint32_t now_ms)
{
    uint32_t reaped = 0u;
    rm_msg_t **link;
    bool tagged;

    if ((tx == NULL) || (tx->pool == NULL)) {
        return 0u;
    }
    /* Transport completion is the normal reclamation path; timeout is only a
     * fallback for lost/never-completed frames.  Tagged completions are
     * matched by token, so a permanently lost notification cannot steal the
     * completion of a later message. */
    tagged = rm_transport_has_tokens(tx->transport);
    if (tagged) {
        uint32_t token;

        while (rm_transport_take_completed_token(tx->transport, &token)) {
            rm_msg_t **cursor = &tx->inflight;
            bool found = false;

            while (*cursor != NULL) {
                rm_msg_t *msg = *cursor;

                if (msg->token == token) {
                    *cursor = msg->next;
                    rm_msgpool_free(tx->pool, msg);
                    if (tx->inflight_count > 0u) {
                        --tx->inflight_count;
                    }
                    ++tx->completed;
                    ++reaped;
                    found = true;
                    break;
                }
                cursor = &msg->next;
            }
            /* Unknown token: a late completion for a timed-out message. */
            if (!found) {
                ++tx->orphaned;
            }
        }
    } else {
        uint32_t done = rm_transport_take_completed(tx->transport);

        while (done != 0u) {
            if (tx->orphaned != 0u) {
                /* Consume a late completion for a message that already timed
                 * out instead of releasing the oldest still-inflight message. */
                --tx->orphaned;
                --done;
                continue;
            }
            if (tx->inflight == NULL) {
                break;
            }
            {
                rm_msg_t *msg = tx->inflight;

                tx->inflight = msg->next;
                rm_msgpool_free(tx->pool, msg);
                if (tx->inflight_count > 0u) {
                    --tx->inflight_count;
                }
            }
            ++tx->completed;
            ++reaped;
            --done;
        }
    }
    link = &tx->inflight;
    while (*link != NULL) {
        rm_msg_t *msg = *link;

        if (rm_msg_expired(msg, now_ms)) {
            if (tagged && (msg->token != 0u)) {
                /* Release any partial fragment state so a permanently lost
                 * notification cannot exhaust the transport's slots. */
                rm_transport_abandon_token(tx->transport, msg->token);
            }
            *link = msg->next;
            rm_msgpool_free(tx->pool, msg);
            ++reaped;
            ++tx->timed_out;
            if (!tagged) {
                ++tx->orphaned;
            }
            if (tx->inflight_count > 0u) {
                --tx->inflight_count;
            }
        } else {
            link = &msg->next;
        }
    }
    return reaped;
}

void rm_proto_tx_release_all(rm_proto_tx_t *tx)
{
    rm_msg_t *msg;

    if ((tx == NULL) || (tx->pool == NULL)) {
        return;
    }
    msg = tx->inflight;
    while (msg != NULL) {
        rm_msg_t *next = msg->next;

        rm_msgpool_free(tx->pool, msg);
        msg = next;
    }
    tx->inflight = NULL;
    tx->inflight_count = 0u;
}

uint32_t rm_proto_tx_inflight(const rm_proto_tx_t *tx)
{
    return (tx == NULL) ? 0u : tx->inflight_count;
}
