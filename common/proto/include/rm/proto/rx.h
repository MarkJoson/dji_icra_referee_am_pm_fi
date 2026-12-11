#ifndef RM_PROTO_RX_H
#define RM_PROTO_RX_H

#include <stddef.h>
#include <stdint.h>

#include "rm/proto/frame.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Space for one maximum-size frame plus resync margin. */
#define RM_PROTO_RX_BUF_LEN (RM_PROTO_MAX_WIRE_LEN + 2u)

typedef void (*rm_proto_rx_cb_t)(void *ctx, const rm_frame_t *frame);

/*
 * Streaming RX framer (vendor 0800c348 family):
 *  - scans a byte stream for 0x5A (leading garbage is dropped),
 *  - reads the 12-bit length word (rejects > 0x200 and resyncs),
 *  - waits for the complete frame, verifies CRC8 then CRC16 (via
 *    rm_frame_parse), decrypts B frames, and emits one rm_frame_t per frame,
 *  - handles partial frames, back-to-back frames and a 0x5A at byte 1.
 * feed() may be called with arbitrary chunks; the callback must not feed the
 * same instance recursively.
 */
typedef struct rm_proto_rx {
    const rm_wire_profile_t *profile;
    uint8_t buf[RM_PROTO_RX_BUF_LEN];
    size_t len;
    rm_proto_rx_cb_t cb;
    void *cb_ctx;
    /* Called on CRC-valid wire bytes before decryption. False consumes a relay. */
    bool (*route_wire)(void *ctx, const uint8_t *wire, size_t len);
    rm_frame_t frame; /* scratch decoded frame passed to the callback */
    uint32_t delivered;
    uint32_t dropped; /* garbage/resync bytes */
    uint32_t errors;  /* length/type/CRC failures */
} rm_proto_rx_t;

rm_proto_err_t rm_proto_rx_init(rm_proto_rx_t *rx,
                                const rm_wire_profile_t *profile,
                                rm_proto_rx_cb_t cb, void *cb_ctx);
rm_proto_err_t rm_proto_rx_feed(rm_proto_rx_t *rx, const uint8_t *data,
                                size_t len);
void rm_proto_rx_reset(rm_proto_rx_t *rx);

#ifdef __cplusplus
}
#endif

#endif /* RM_PROTO_RX_H */
