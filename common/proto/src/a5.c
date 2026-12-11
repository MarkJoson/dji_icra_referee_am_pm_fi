#include "rm/proto/a5.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "rm/core/endian.h"
#include "rm/crypto/crc.h"

rm_proto_err_t rm_a5_pack(const rm_a5_frame_t *frame, uint8_t *buf,
                          size_t cap, size_t *out_len)
{
    size_t total;
    uint16_t crc16;

    if ((frame == NULL) || (buf == NULL) || (out_len == NULL)) {
        return RM_PROTO_ERR_INVALID;
    }
    if (frame->payload_len > (uint16_t)RM_A5_MAX_PAYLOAD) {
        return RM_PROTO_ERR_TOO_LARGE;
    }
    total = (size_t)frame->payload_len + 9u;
    if (total > cap) {
        return RM_PROTO_ERR_TOO_LARGE;
    }

    buf[0] = (uint8_t)RM_A5_MAGIC;
    rm_put_le16(&buf[1], frame->payload_len);
    buf[3] = frame->seq;
    buf[4] = rm_crc8_calc(buf, 4u, (uint8_t)RM_A5_CRC8_INIT);
    rm_put_le16(&buf[5], frame->cmd);
    if (frame->payload_len != 0u) {
        memcpy(&buf[RM_A5_HDR_LEN], frame->payload,
               (size_t)frame->payload_len);
    }
    crc16 = rm_crc16_calc(buf, total - 2u, (uint16_t)RM_A5_CRC16_INIT);
    rm_put_le16(&buf[total - 2u], crc16);
    *out_len = total;
    return RM_PROTO_OK;
}

rm_proto_err_t rm_a5_unpack(const uint8_t *buf, size_t avail,
                            rm_a5_frame_t *frame, size_t *consumed)
{
    size_t total;
    uint16_t payload_len;
    uint16_t crc16;

    if ((buf == NULL) || (frame == NULL)) {
        return RM_PROTO_ERR_INVALID;
    }
    if (avail < 1u) {
        return RM_PROTO_ERR_SHORT;
    }
    if (buf[0] != (uint8_t)RM_A5_MAGIC) {
        return RM_PROTO_ERR_NO_FRAME;
    }
    if (avail < 3u) {
        return RM_PROTO_ERR_SHORT;
    }
    payload_len = rm_get_le16(&buf[1]);
    if (payload_len > (uint16_t)RM_A5_MAX_PAYLOAD) {
        return RM_PROTO_ERR_TOO_LARGE;
    }
    total = (size_t)payload_len + 9u;
    if (avail < total) {
        return RM_PROTO_ERR_SHORT;
    }
    if (buf[4] != rm_crc8_calc(buf, 4u, (uint8_t)RM_A5_CRC8_INIT)) {
        return RM_PROTO_ERR_CRC8;
    }
    crc16 = rm_crc16_calc(buf, total - 2u, (uint16_t)RM_A5_CRC16_INIT);
    if (rm_get_le16(&buf[total - 2u]) != crc16) {
        return RM_PROTO_ERR_CRC16;
    }

    memset(frame, 0, sizeof(*frame));
    frame->seq = buf[3];
    frame->cmd = rm_get_le16(&buf[5]);
    frame->payload_len = payload_len;
    if (payload_len != 0u) {
        memcpy(frame->payload, &buf[RM_A5_HDR_LEN], (size_t)payload_len);
    }
    if (consumed != NULL) {
        *consumed = total;
    }
    return RM_PROTO_OK;
}

rm_proto_err_t rm_a5_validate(const uint8_t *buf, size_t avail,
                              size_t *frame_len)
{
    rm_a5_frame_t scratch;

    return rm_a5_unpack(buf, avail, &scratch, frame_len);
}
