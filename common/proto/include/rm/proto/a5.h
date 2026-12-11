#ifndef RM_PROTO_A5_H
#define RM_PROTO_A5_H

#include <stddef.h>
#include <stdint.h>

#include "rm/proto/wire.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * PM-only 0xA5 CAN extension frame (vendor 0802899c pack / 08028a3c parse).
 * Kept separate from the A/B profile codec.  Wire layout:
 *   +0      0xA5
 *   +1..2   16-bit payload length (LE), must be < 0x77 (max 0x76)
 *   +3      8-bit sequence
 *   +4      CRC8 over +0..+3, seed 0xFF
 *   +5..6   16-bit cmd/id (LE)
 *   +7..    payload
 *   tail    CRC16 (LE) over header+cmd+payload, seed 0xFFFF
 * Total = payload_len + 9.
 */
#define RM_A5_MAGIC 0xA5u
#define RM_A5_HDR_LEN 7u
#define RM_A5_MAX_PAYLOAD 0x76u
#define RM_A5_MAX_FRAME_LEN (RM_A5_MAX_PAYLOAD + 9u)
#define RM_A5_CRC8_INIT 0x00FFu
#define RM_A5_CRC16_INIT 0xFFFFu

typedef struct rm_a5_frame {
    uint8_t seq;
    uint16_t cmd;
    uint16_t payload_len;
    uint8_t payload[RM_A5_MAX_PAYLOAD];
} rm_a5_frame_t;

rm_proto_err_t rm_a5_pack(const rm_a5_frame_t *frame, uint8_t *buf,
                          size_t cap, size_t *out_len);
rm_proto_err_t rm_a5_unpack(const uint8_t *buf, size_t avail,
                            rm_a5_frame_t *frame, size_t *consumed);
rm_proto_err_t rm_a5_validate(const uint8_t *buf, size_t avail,
                              size_t *frame_len);

#ifdef __cplusplus
}
#endif

#endif /* RM_PROTO_A5_H */
