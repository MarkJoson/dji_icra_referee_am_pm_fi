#ifndef RM_PROTO_TRANSPORT_H
#define RM_PROTO_TRANSPORT_H

#include <stddef.h>
#include <stdint.h>

#include "rm/proto/wire.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct rm_transport rm_transport_t;

typedef struct rm_transport_cfg {
    uint32_t rx_id;
    uint32_t tx_id;
    uint32_t flags;
} rm_transport_cfg_t;

typedef struct rm_transport_ops {
    rm_err_t (*init)(rm_transport_t *t, const rm_transport_cfg_t *cfg);
    rm_err_t (*send)(rm_transport_t *t, const uint8_t *data, size_t len);
    size_t (*read)(rm_transport_t *t, uint8_t *buf, size_t cap);
    void (*poll)(rm_transport_t *t);
    /* Number of queued transmissions confirmed complete since the last call.
     * Legacy count API used when the transport has no token support. */
    uint32_t (*take_completed)(rm_transport_t *t);
    /* Tagged send/completion: one completion token is reported per message
     * after all of its fragments have been accepted by the HAL. */
    rm_err_t (*send_tagged)(rm_transport_t *t, const uint8_t *data, size_t len,
                            uint32_t token);
    bool (*take_completed_token)(rm_transport_t *t, uint32_t *token);
    /* The TX layer timed out a tagged message: drop any partial completion
     * state so a lost fragment notification cannot leak slots forever. */
    void (*abandon_token)(rm_transport_t *t, uint32_t token);
} rm_transport_ops_t;

struct rm_transport {
    const rm_transport_ops_t *ops;
    void *impl;
};

rm_err_t rm_transport_init(rm_transport_t *t, const rm_transport_cfg_t *cfg);
rm_err_t rm_transport_send(rm_transport_t *t, const uint8_t *data,
                           size_t len);
size_t rm_transport_read(rm_transport_t *t, uint8_t *buf, size_t cap);
void rm_transport_poll(rm_transport_t *t);
uint32_t rm_transport_take_completed(rm_transport_t *t);

/* Falls back to the untagged send when the transport has no tag support. */
rm_err_t rm_transport_send_tagged(rm_transport_t *t, const uint8_t *data,
                                  size_t len, uint32_t token);
/* Returns false when the transport has no token support or none is queued. */
bool rm_transport_take_completed_token(rm_transport_t *t, uint32_t *token);
bool rm_transport_has_tokens(const rm_transport_t *t);
/* Safe no-op when the transport has no per-message state. */
void rm_transport_abandon_token(rm_transport_t *t, uint32_t token);

/* ------------------------------------------------------------------------- */
/* Mock transport: queues whole frames in memory (host tests / SIL).          */
/* ------------------------------------------------------------------------- */

#define RM_MOCK_TRANSPORT_DEPTH 8u
#define RM_TRANSPORT_COMPLETION_DEPTH 64u

typedef struct rm_mock_frame {
    uint8_t data[RM_PROTO_MAX_WIRE_LEN];
    size_t len;
} rm_mock_frame_t;

typedef struct rm_mock_transport {
    rm_transport_t base;
    rm_mock_frame_t queue[RM_MOCK_TRANSPORT_DEPTH];
    size_t head;
    size_t tail;
    size_t count;
    uint32_t sent;
    uint32_t overflow;
    uint32_t completed;
    uint32_t pending_tokens[RM_TRANSPORT_COMPLETION_DEPTH];
    size_t pending_head;
    size_t pending_count;
    uint32_t completed_tokens[RM_TRANSPORT_COMPLETION_DEPTH];
    size_t completed_head;
    size_t completed_count;
} rm_mock_transport_t;

void rm_mock_transport_init(rm_mock_transport_t *mock);
size_t rm_mock_transport_pending(const rm_mock_transport_t *mock);
/* Emulate the bus/HAL signalling that queued frames were transmitted. */
void rm_mock_transport_complete(rm_mock_transport_t *mock, uint32_t count);

/* Test hook: drop the oldest pending completion tags as if their notification
 * had been permanently lost. */
void rm_mock_transport_lose_pending(rm_mock_transport_t *mock, uint32_t count);

/* ------------------------------------------------------------------------- */
/* FI CAN transport: classic CAN, <=8 data bytes per frame, no wire prefix.   */
/*                                                                           */
/* RX descriptor is local (not on the wire), 20 bytes:                       */
/*   +0x00 destination CAN ID (u32 LE)                                       */
/*   +0x0A DLC                                                               */
/*   +0x0B .. +0x12 data (8 bytes)                                           */
/* Frames of the configured RX id are reassembled into a 0x5A byte stream.   */
/* ------------------------------------------------------------------------- */

#define RM_CAN_DATA_MAX 8u
#define RM_FI_CAN_DESC_SIZE 20u
#define RM_FI_CAN_DESC_ID_OFF 0x00u
#define RM_FI_CAN_DESC_DLC_OFF 0x0Au
#define RM_FI_CAN_DESC_DATA_OFF 0x0Bu
#define RM_FI_CAN_TX_MAX_FRAMES 68u
#define RM_FI_CAN_RX_STREAM_LEN (2u * RM_PROTO_MAX_WIRE_LEN)

typedef struct rm_can_frame {
    uint32_t id;
    uint8_t dlc;
    uint8_t data[RM_CAN_DATA_MAX];
    /* Set by rm_fi_can_transport_take; pass it back to complete exactly that
     * fragment, so a lost notification for one message cannot shift the
     * attribution of another. */
    uint32_t tag;
} rm_can_frame_t;

typedef struct rm_fi_can_transport {
    rm_transport_t base;
    const rm_wire_profile_t *profile;
    uint32_t rx_id;
    uint32_t tx_id;
    rm_can_frame_t tx[RM_FI_CAN_TX_MAX_FRAMES];
    uint32_t tx_token[RM_FI_CAN_TX_MAX_FRAMES];
    uint8_t tx_last[RM_FI_CAN_TX_MAX_FRAMES];
    size_t tx_count;
    size_t tx_head;
    rm_can_frame_t taken[RM_FI_CAN_TX_MAX_FRAMES];
    uint32_t taken_tag[RM_FI_CAN_TX_MAX_FRAMES];
    uint32_t taken_token[RM_FI_CAN_TX_MAX_FRAMES];
    uint8_t taken_last[RM_FI_CAN_TX_MAX_FRAMES];
    uint8_t taken_used[RM_FI_CAN_TX_MAX_FRAMES];
    uint32_t msg_token[RM_FI_CAN_TX_MAX_FRAMES];
    uint8_t msg_remaining[RM_FI_CAN_TX_MAX_FRAMES];
    uint8_t msg_emitted[RM_FI_CAN_TX_MAX_FRAMES];
    uint32_t next_tag;
    uint32_t completed_tokens[RM_TRANSPORT_COMPLETION_DEPTH];
    size_t completed_head;
    size_t completed_count;
    uint32_t tx_completed;
    uint8_t rx_stream[RM_FI_CAN_RX_STREAM_LEN];
    size_t rx_len;
    uint32_t rx_other_id;
    uint32_t rx_overflow;
    uint32_t tx_overflow;
} rm_fi_can_transport_t;

void rm_fi_can_transport_init(rm_fi_can_transport_t *t,
                              const rm_wire_profile_t *profile, uint32_t rx_id,
                              uint32_t tx_id);
void rm_fi_can_transport_reset(rm_fi_can_transport_t *t);

void rm_fi_can_desc_from_frame(const rm_can_frame_t *frame,
                               uint8_t desc[RM_FI_CAN_DESC_SIZE]);
rm_err_t rm_fi_can_desc_to_frame(const uint8_t desc[RM_FI_CAN_DESC_SIZE],
                                 rm_can_frame_t *frame);

/* Append one reassembled CAN payload; ignores frames from other ids. */
rm_err_t rm_fi_can_transport_receive(rm_fi_can_transport_t *t,
                                     const uint8_t desc[RM_FI_CAN_DESC_SIZE]);

/* Pop the next queued CAN frame for the HAL, and report completed sends so the
 * common TX layer can reclaim its message objects before the timeout. */
rm_err_t rm_fi_can_transport_take(rm_fi_can_transport_t *t,
                                  rm_can_frame_t *frame);
void rm_fi_can_transport_complete(rm_fi_can_transport_t *t, uint32_t count);
/* Complete the specific fragment returned by take().  Out-of-date/unknown
 * tags (for example a completion for a timed-out message) are ignored. */
rm_err_t rm_fi_can_transport_complete_frame(rm_fi_can_transport_t *t,
                                            uint32_t tag);

#ifdef __cplusplus
}
#endif

#endif /* RM_PROTO_TRANSPORT_H */
