#ifndef RM_PROTO_TX_H
#define RM_PROTO_TX_H

#include <stddef.h>
#include <stdint.h>

#include "rm/proto/frame.h"
#include "rm/proto/msgpool.h"
#include "rm/proto/transport.h"
#include "rm/proto/wire.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Minimal TX/message orchestration (vendor 0800c9cc / 0800ca78 / 0800cbfc):
 * allocate a message block from the pool, fill payload + sequence metadata,
 * pack the A/B frame into a transient wire buffer, hand it to the transport,
 * and keep the message on an in-flight list until the 2000 ms timeout.
 * There is no automatic retransmit (vendor behaviour); poll() only reclaims
 * expired blocks.
 */
typedef struct rm_proto_tx {
    const rm_wire_profile_t *profile;
    rm_msgpool_t *pool;
    rm_transport_t *transport;
    rm_msg_t *inflight;
    uint32_t inflight_count;
    uint32_t sent;
    uint32_t failed;
    uint32_t timed_out;
    uint32_t completed;
    uint32_t orphaned; /* late completions for already-timed-out messages */
    uint32_t crypto_plain; /* crypto disabled: sent as plaintext, flags cleared */
    uint32_t next_token; /* tagged completion sequence, never 0 */
} rm_proto_tx_t;

rm_proto_err_t rm_proto_tx_init(rm_proto_tx_t *tx,
                                const rm_wire_profile_t *profile,
                                rm_msgpool_t *pool,
                                rm_transport_t *transport);

/* frame->seq != 0 keeps the caller sequence; 0 uses the pool-assigned seq.
 * Returns 0x0F when the pool is empty or the transport send fails. */
rm_proto_err_t rm_proto_tx_submit(rm_proto_tx_t *tx, const rm_frame_t *frame,
                                  uint32_t now_ms);

/* Free messages whose 2000 ms lifetime elapsed; returns the number reaped. */
uint32_t rm_proto_tx_poll(rm_proto_tx_t *tx, uint32_t now_ms);
void rm_proto_tx_release_all(rm_proto_tx_t *tx);
uint32_t rm_proto_tx_inflight(const rm_proto_tx_t *tx);

#ifdef __cplusplus
}
#endif

#endif /* RM_PROTO_TX_H */
