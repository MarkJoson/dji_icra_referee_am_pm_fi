#include "rm/proto/frame.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "rm/core/endian.h"
#include "rm/crypto/crc.h"
#include "rm/crypto/xtea.h"
#include "rm/proto/protocol_constants.h"

const uint8_t rm_proto_xtea_key[16] = {
    0x2Bu, 0x7Eu, 0x15u, 0x16u, 0x28u, 0xAEu, 0xD2u, 0xA6u,
    0xABu, 0xF7u, 0x15u, 0x88u, 0x09u, 0xCFu, 0x4Fu, 0x3Cu,
};

const uint8_t rm_proto_xtea_iv[8] = {
    0xF0u, 0xF1u, 0xF2u, 0xF3u, 0xF4u, 0xF5u, 0xF6u, 0xF7u,
};

static bool s_crypto_enabled = true;

void rm_frame_crypto_set_enabled(bool enabled)
{
    s_crypto_enabled = enabled;
}

bool rm_frame_crypto_enabled(void)
{
    return s_crypto_enabled;
}

static size_t a_field(const rm_wire_profile_t *p, uint8_t off)
{
    return (size_t)p->a_base + (size_t)off;
}

static rm_proto_err_t locate_header(const uint8_t *buf, size_t avail,
                                    size_t *start)
{
    if (buf == NULL) {
        return RM_PROTO_ERR_INVALID;
    }
    if (avail == 0u) {
        return RM_PROTO_ERR_SHORT;
    }
    if (buf[0] == RM_PROTO_SOF) {
        *start = 0u;
        return RM_PROTO_OK;
    }
    if ((avail >= 2u) && (buf[1] == RM_PROTO_SOF)) {
        *start = 1u;
        return RM_PROTO_OK;
    }
    return RM_PROTO_ERR_NO_FRAME;
}

static rm_proto_err_t read_length(const rm_wire_profile_t *p,
                                  const uint8_t *buf, size_t start,
                                  size_t avail, size_t len_off,
                                  size_t payload_off, uint16_t *payload_len,
                                  uint16_t *len_flags, size_t *total)
{
    uint16_t word;

    if ((start + len_off + 2u) > avail) {
        return RM_PROTO_ERR_SHORT;
    }
    word = rm_get_le16(&buf[start + len_off]);
    *payload_len = (uint16_t)(word & RM_LEN_WORD_LENGTH_MASK);
    *len_flags = (uint16_t)(word >> RM_LEN_WORD_FLAGS_SHIFT);
    if (*payload_len > p->max_frame_len) {
        return RM_PROTO_ERR_TOO_LARGE;
    }
    *total = payload_off + (size_t)*payload_len + 2u;
    if ((start + *total) > avail) {
        return RM_PROTO_ERR_SHORT;
    }
    return RM_PROTO_OK;
}

static void get_addr(const uint8_t *frame, size_t off, rm_addr_t *addr)
{
    addr->type = frame[off];
    addr->id = frame[off + 1u];
}

static void put_addr(uint8_t *frame, size_t off, const rm_addr_t *addr)
{
    frame[off] = addr->type;
    frame[off + 1u] = addr->id;
}

static void pack_b_header(const rm_wire_profile_t *profile, uint8_t *out,
                          uint16_t len_word, const rm_addr_t *robot,
                          const rm_addr_t *receiver, const rm_addr_t *sender,
                          uint16_t seq, uint8_t flags, uint16_t cmd)
{
    out[0] = RM_PROTO_SOF;
    rm_put_le16(&out[profile->b_len_off], len_word);
    put_addr(out, profile->b_robot_off, robot);
    put_addr(out, profile->b_receiver_off, receiver);
    put_addr(out, profile->b_sender_off, sender);
    rm_put_le16(&out[profile->b_seq_off], seq);
    out[profile->b_flags_off] = flags;
    rm_put_le16(&out[profile->b_cmd_off], cmd);
}

size_t rm_frame_pack_ack(const rm_wire_profile_t *profile,
                         const rm_frame_t *request, rm_addr_t robot,
                         rm_addr_t sender, uint8_t out[RM_FRAME_ACK_WIRE_LEN])
{
    pack_b_header(profile, out, RM_LEN_WORD_TYPE_B | RM_FRAME_ACK_PAYLOAD_LEN,
                  &robot,
                  &request->sender, &sender, request->seq, RM_FRAME_ACK_RESP,
                  request->wire_cmd);
    rm_put_le16(&out[profile->b_payload_off], request->seq);
    rm_crc8_append(out, profile->b_crc8_off + 1u);
    rm_crc16_append(out, RM_FRAME_ACK_WIRE_LEN);
    return RM_FRAME_ACK_WIRE_LEN;
}

static rm_proto_err_t unpack_common(const rm_wire_profile_t *profile,
                                    const uint8_t *buf, size_t avail,
                                    rm_frame_kind_t kind, rm_frame_t *frame,
                                    size_t *consumed)
{
    size_t start;
    size_t len_off;
    size_t payload_off;
    size_t crc8_off;
    size_t total;
    uint16_t payload_len;
    uint16_t len_flags;
    rm_proto_err_t rc;
    const uint8_t *f;

    if (profile == NULL) {
        return RM_PROTO_ERR_INVALID;
    }
    rc = locate_header(buf, avail, &start);
    if (rc != RM_PROTO_OK) {
        return rc;
    }

    if (kind == RM_FRAME_KIND_A) {
        len_off = a_field(profile, profile->a_len_off);
        payload_off = a_field(profile, profile->a_payload_off);
        crc8_off = a_field(profile, profile->a_crc8_off);
    } else {
        len_off = (size_t)profile->b_len_off;
        payload_off = (size_t)profile->b_payload_off;
        crc8_off = (size_t)profile->b_crc8_off;
    }

    rc = read_length(profile, buf, start, avail, len_off, payload_off,
                     &payload_len, &len_flags, &total);
    if (rc != RM_PROTO_OK) {
        return rc;
    }

    f = &buf[start];
    if (crc8_off > total) {
        return RM_PROTO_ERR_INVALID;
    }
    if (!rm_crc8_verify(f, crc8_off + 1u)) {
        return RM_PROTO_ERR_CRC8;
    }
    if (!rm_crc16_verify(f, total)) {
        return RM_PROTO_ERR_CRC16;
    }
    if ((kind == RM_FRAME_KIND_B) &&
        ((f[profile->b_flags_off] & RM_FRAME_B_MODE_MASK) ==
         RM_FRAME_B_MODE_XTEA_CBC) &&
        !s_crypto_enabled) {
        /* Vendor crypto-disabled path: no decryption, signal 0x19. */
        return RM_PROTO_ERR_CRYPTO;
    }
    if (kind == RM_FRAME_KIND_B) {
        uint8_t wire_mode =
            (uint8_t)(f[profile->b_flags_off] & RM_FRAME_B_MODE_MASK);

        if ((wire_mode != RM_FRAME_B_MODE_PLAINTEXT) &&
            (wire_mode != RM_FRAME_B_MODE_XTEA_CBC)) {
            /* Validate and unpack must classify an unknown mode identically. */
            return s_crypto_enabled ? RM_PROTO_ERR_CRYPTO_MODE
                                    : RM_PROTO_ERR_CRYPTO;
        }
    }

    if (frame != NULL) {
        memset(frame, 0, sizeof(*frame));
        frame->kind = kind;
        frame->len_flags = len_flags;
        frame->payload_len = payload_len;

        if (kind == RM_FRAME_KIND_A) {
            frame->seq = rm_get_le16(&f[a_field(profile, profile->a_seq_off)]);
            get_addr(f, a_field(profile, profile->a_robot_off),
                     &frame->robot);
            get_addr(f, a_field(profile, profile->a_receiver_off),
                     &frame->receiver);
            get_addr(f, a_field(profile, profile->a_sender_off),
                     &frame->sender);
            frame->cmd = rm_get_le16(&f[a_field(profile, profile->a_cmd_off)]);
            frame->wire_cmd = frame->cmd;
            frame->flags = 0u;
            memcpy(frame->payload, &f[payload_off], (size_t)payload_len);
        } else {
            uint8_t flags;

            frame->seq = rm_get_le16(&f[profile->b_seq_off]);
            get_addr(f, (size_t)profile->b_robot_off, &frame->robot);
            get_addr(f, (size_t)profile->b_receiver_off, &frame->receiver);
            get_addr(f, (size_t)profile->b_sender_off, &frame->sender);
            flags = f[profile->b_flags_off];
            frame->flags = flags;
            frame->wire_cmd = rm_get_le16(&f[profile->b_cmd_off]);

            if ((flags & RM_FRAME_B_MODE_MASK) == RM_FRAME_B_MODE_XTEA_CBC) {
                uint8_t tmp[RM_PROTO_MAX_PAYLOAD + 8u];
                size_t extra;
                size_t span;

                if (profile->b_payload_off < profile->b_cmd_off) {
                    return RM_PROTO_ERR_INVALID;
                }
                extra = (size_t)profile->b_payload_off -
                        (size_t)profile->b_cmd_off;
                span = extra + (size_t)payload_len;
                if ((span > sizeof(tmp)) || (span > (total - 2u))) {
                    return RM_PROTO_ERR_TOO_LARGE;
                }
                memcpy(tmp, &f[profile->b_cmd_off], span);
                {
                    rm_xtea_ctx_t ctx;

                    rm_xtea_init(&ctx, rm_proto_xtea_key, rm_proto_xtea_iv);
                    rm_xtea_cbc_decrypt(&ctx, tmp, tmp, span);
                }
                frame->cmd = rm_get_le16(tmp);
                memcpy(frame->payload, &tmp[extra], (size_t)payload_len);
            } else {
                frame->cmd = frame->wire_cmd;
                memcpy(frame->payload, &f[payload_off],
                       (size_t)payload_len);
            }
        }
    }

    if (consumed != NULL) {
        *consumed = start + total;
    }
    return RM_PROTO_OK;
}

static rm_proto_err_t pack_common(const rm_wire_profile_t *profile,
                                  const rm_frame_t *frame, uint8_t *buf,
                                  size_t cap, size_t *out_len,
                                  rm_frame_kind_t kind)
{
    size_t payload_off;
    size_t crc8_off;
    size_t total;
    uint16_t word;
    rm_proto_err_t result = RM_PROTO_OK;

    if ((profile == NULL) || (frame == NULL) || (buf == NULL) ||
        (out_len == NULL)) {
        return RM_PROTO_ERR_INVALID;
    }
    if ((frame->payload_len > profile->max_frame_len) ||
        (frame->payload_len > RM_PROTO_MAX_PAYLOAD)) {
        return RM_PROTO_ERR_TOO_LARGE;
    }
    /* With crypto disabled the vendor falls back to a plaintext frame and
     * reports 0x19 for every non-zero mode, including unknown modes.  Only
     * the crypto-enabled path rejects an unknown mode with 0x0D. */
    if ((kind == RM_FRAME_KIND_B) &&
        ((frame->flags & RM_FRAME_B_MODE_MASK) != RM_FRAME_B_MODE_PLAINTEXT) &&
        ((frame->flags & RM_FRAME_B_MODE_MASK) != RM_FRAME_B_MODE_XTEA_CBC) &&
        s_crypto_enabled) {
        return RM_PROTO_ERR_CRYPTO_MODE;
    }

    if (kind == RM_FRAME_KIND_A) {
        payload_off = a_field(profile, profile->a_payload_off);
        crc8_off = a_field(profile, profile->a_crc8_off);
    } else {
        payload_off = (size_t)profile->b_payload_off;
        crc8_off = (size_t)profile->b_crc8_off;
    }
    total = payload_off + (size_t)frame->payload_len + 2u;
    if ((total > cap) || (total > RM_PROTO_MAX_WIRE_LEN)) {
        return RM_PROTO_ERR_TOO_LARGE;
    }

    buf[0] = RM_PROTO_SOF;
    if (kind == RM_FRAME_KIND_A) {
        /* Vendor A packer clears the high nibble: 0x5A frames are type 0. */
        word = (uint16_t)(frame->payload_len & RM_LEN_WORD_LENGTH_MASK);
        rm_put_le16(&buf[a_field(profile, profile->a_len_off)], word);
        rm_put_le16(&buf[a_field(profile, profile->a_seq_off)], frame->seq);
        put_addr(buf, a_field(profile, profile->a_robot_off), &frame->robot);
        put_addr(buf, a_field(profile, profile->a_receiver_off),
                 &frame->receiver);
        put_addr(buf, a_field(profile, profile->a_sender_off),
                 &frame->sender);
        rm_put_le16(&buf[a_field(profile, profile->a_cmd_off)], frame->cmd);
        memcpy(&buf[payload_off], frame->payload, (size_t)frame->payload_len);
    } else {
        /* Vendor B packer copies the message type into the high nibble. */
        word = (uint16_t)(((uint16_t)(frame->len_flags & RM_LEN_WORD_FLAGS_MASK)
                           << RM_LEN_WORD_FLAGS_SHIFT) |
                          (frame->payload_len & RM_LEN_WORD_LENGTH_MASK));
        pack_b_header(profile, buf, word, &frame->robot, &frame->receiver,
                      &frame->sender, frame->seq, frame->flags, frame->cmd);
        memcpy(&buf[payload_off], frame->payload, (size_t)frame->payload_len);

        if ((frame->flags & RM_FRAME_B_MODE_MASK) ==
            RM_FRAME_B_MODE_XTEA_CBC) {
            size_t extra;
            size_t span;

            if (profile->b_payload_off < profile->b_cmd_off) {
                return RM_PROTO_ERR_INVALID;
            }
            extra = (size_t)profile->b_payload_off -
                    (size_t)profile->b_cmd_off;
            span = extra + (size_t)frame->payload_len;
            if (s_crypto_enabled) {
                rm_xtea_ctx_t ctx;

                rm_xtea_init(&ctx, rm_proto_xtea_key, rm_proto_xtea_iv);
                /* Vendor encrypts cmd+payload (starts at b_cmd_off). */
                rm_xtea_cbc_encrypt(&ctx, &buf[profile->b_cmd_off],
                                    &buf[profile->b_cmd_off], span);
            } else {
                /* Vendor crypto-disabled path: keep plaintext, clear the
                 * low 3 flag bits on the wire, report 0x19. */
                buf[profile->b_flags_off] =
                    (uint8_t)(buf[profile->b_flags_off] & RM_FRAME_B_FLAGS_MASK);
                result = RM_PROTO_ERR_CRYPTO;
            }
        } else if ((frame->flags & RM_FRAME_B_MODE_MASK) !=
                   RM_FRAME_B_MODE_PLAINTEXT) {
            /* Unknown mode with crypto disabled: send the plaintext fallback. */
            buf[profile->b_flags_off] =
                (uint8_t)(buf[profile->b_flags_off] & RM_FRAME_B_FLAGS_MASK);
            result = RM_PROTO_ERR_CRYPTO;
        }
    }

    rm_crc8_append(buf, crc8_off + 1u);
    rm_crc16_append(buf, total);

    *out_len = total;
    return result;
}

rm_proto_err_t rm_frame_pack_a(const rm_wire_profile_t *profile,
                               const rm_frame_t *frame, uint8_t *buf,
                               size_t cap, size_t *out_len)
{
    return pack_common(profile, frame, buf, cap, out_len, RM_FRAME_KIND_A);
}

rm_proto_err_t rm_frame_pack_b(const rm_wire_profile_t *profile,
                               const rm_frame_t *frame, uint8_t *buf,
                               size_t cap, size_t *out_len)
{
    return pack_common(profile, frame, buf, cap, out_len, RM_FRAME_KIND_B);
}

rm_proto_err_t rm_frame_unpack_a(const rm_wire_profile_t *profile,
                                 const uint8_t *buf, size_t avail,
                                 rm_frame_t *frame, size_t *consumed)
{
    return unpack_common(profile, buf, avail, RM_FRAME_KIND_A, frame,
                         consumed);
}

rm_proto_err_t rm_frame_unpack_b(const rm_wire_profile_t *profile,
                                 const uint8_t *buf, size_t avail,
                                 rm_frame_t *frame, size_t *consumed)
{
    return unpack_common(profile, buf, avail, RM_FRAME_KIND_B, frame,
                         consumed);
}

rm_proto_err_t rm_frame_validate_a(const rm_wire_profile_t *profile,
                                   const uint8_t *buf, size_t avail,
                                   size_t *frame_len)
{
    return unpack_common(profile, buf, avail, RM_FRAME_KIND_A, NULL,
                         frame_len);
}

rm_proto_err_t rm_frame_validate_b(const rm_wire_profile_t *profile,
                                   const uint8_t *buf, size_t avail,
                                   size_t *frame_len)
{
    return unpack_common(profile, buf, avail, RM_FRAME_KIND_B, NULL,
                         frame_len);
}

rm_proto_err_t rm_frame_parse(const rm_wire_profile_t *profile,
                              const uint8_t *buf, size_t avail,
                              rm_frame_t *frame, size_t *consumed)
{
    size_t start;
    size_t len_off;
    uint16_t word;
    uint16_t flags;
    rm_proto_err_t rc;

    if ((profile == NULL) || (frame == NULL)) {
        return RM_PROTO_ERR_INVALID;
    }
    rc = locate_header(buf, avail, &start);
    if (rc != RM_PROTO_OK) {
        return rc;
    }
    len_off = a_field(profile, profile->a_len_off);
    if ((start + len_off + 2u) > avail) {
        return RM_PROTO_ERR_SHORT;
    }
    word = rm_get_le16(&buf[start + len_off]);
    if ((word & RM_LEN_WORD_LENGTH_MASK) > profile->max_frame_len) {
        return RM_PROTO_ERR_TOO_LARGE;
    }
    flags = (uint16_t)(word >> RM_LEN_WORD_FLAGS_SHIFT);

    if (flags == 0u) {
        rc = rm_frame_unpack_a(profile, buf, avail, frame, consumed);
        if (rc == RM_PROTO_OK) {
            return RM_PROTO_OK;
        }
        if (rm_frame_unpack_b(profile, buf, avail, frame, consumed) ==
            RM_PROTO_OK) {
            return RM_PROTO_OK;
        }
        return rc;
    }
    if (flags == 1u) {
        rc = rm_frame_unpack_b(profile, buf, avail, frame, consumed);
        if (rc == RM_PROTO_OK) {
            return RM_PROTO_OK;
        }
        if (rm_frame_unpack_a(profile, buf, avail, frame, consumed) ==
            RM_PROTO_OK) {
            return RM_PROTO_OK;
        }
        return rc;
    }
    return RM_PROTO_ERR_INVALID;
}
