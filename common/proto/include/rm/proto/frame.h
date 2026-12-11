#ifndef RM_PROTO_FRAME_H
#define RM_PROTO_FRAME_H

#include <stddef.h>
#include <stdint.h>

#include "rm/proto/wire.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct rm_addr {
    uint8_t type;
    uint8_t id;
} rm_addr_t;

typedef enum {
    RM_FRAME_KIND_A = 0, /* 0x5A + 14-byte header + payload + CRC16 */
    RM_FRAME_KIND_B = 1  /* 0x5A + 15-byte header + payload + CRC16 */
} rm_frame_kind_t;

#define RM_FRAME_ACK_REQ 0x20u
#define RM_FRAME_ACK_RESP 0x80u
/* B-frame flag bit 1: the frame body (cmd + payload) is XTEA-encrypted.
 * Matches FI_REPORT_FLAGS_XTEA in the FI firmware; the decryptor keys on
 * (flags & 7) == 2, so this bit doubles as the vendor content marker. */
#define RM_FRAME_FLAG_XTEA 0x02u
#define RM_FRAME_ACK_PAYLOAD_LEN 2u
#define RM_FRAME_ACK_WIRE_LEN 19u

/*
 * Decoded frame.  `payload_len` is the 12-bit length field value; the payload
 * is copied into this object so decrypted B frames never alias wire bytes.
 * `len_flags` is the high nibble of the length word.  A frames always carry 0;
 * B frames use it as the vendor message-type marker (normally 1).
 * `flags` is the B-frame byte at b_flags_off (0 for A frames).
 */
typedef struct rm_frame {
    rm_frame_kind_t kind;
    uint16_t len_flags;
    uint16_t seq;
    rm_addr_t robot;
    rm_addr_t receiver;
    rm_addr_t sender;
    uint16_t cmd;
    uint16_t wire_cmd; /* received command word before B-frame decryption */
    uint8_t flags;
    uint16_t payload_len;
    uint8_t payload[RM_PROTO_MAX_PAYLOAD];
} rm_frame_t;

static inline bool rm_frame_ack_requested(const rm_frame_t *frame)
{
    return (frame->kind == RM_FRAME_KIND_B) &&
           ((frame->flags & 0xE0u) == RM_FRAME_ACK_REQ);
}

size_t rm_frame_pack_ack(const rm_wire_profile_t *profile,
                         const rm_frame_t *request, rm_addr_t robot,
                         rm_addr_t sender, uint8_t out[RM_FRAME_ACK_WIRE_LEN]);

/* Vendor XTEA key/IV shared by AM/FI/PM (RFC3602 test constants). */
extern const uint8_t rm_proto_xtea_key[16];
extern const uint8_t rm_proto_xtea_iv[8];

/*
 * Crypto availability mirrors the vendor global enable byte (AM 0x0800c318,
 * PM 0x0802b988, FI equivalent).  Enabled by default.  When disabled and a
 * B frame has (flags & 7) == 2, pack_b leaves the data plaintext, clears the
 * low 3 flag bits on the wire and returns RM_PROTO_ERR_CRYPTO (0x19);
 * unpack_b returns 0x19 without decrypting.  This is the vendor fallback.
 */
void rm_frame_crypto_set_enabled(bool enabled);
bool rm_frame_crypto_enabled(void);

/* Pack a complete frame.  `len_flags` must be 0 for A frames; B frames keep
 * the low 4 bits of frame->len_flags.  Returns RM_PROTO_OK or an error code;
 * *out_len receives the total number of bytes written. */
rm_proto_err_t rm_frame_pack_a(const rm_wire_profile_t *profile,
                               const rm_frame_t *frame, uint8_t *buf,
                               size_t cap, size_t *out_len);
rm_proto_err_t rm_frame_pack_b(const rm_wire_profile_t *profile,
                               const rm_frame_t *frame, uint8_t *buf,
                               size_t cap, size_t *out_len);

/* Unpack a typed frame.  The parser tolerates 0x5A at buf[0] or buf[1].
 * Header CRC8 is checked first, then the complete-frame CRC16; a B frame with
 * (flags & 7) == 2 has cmd+payload decrypted (vendor range).  *consumed
 * receives the number of input bytes used, including a skipped leading byte. */
rm_proto_err_t rm_frame_unpack_a(const rm_wire_profile_t *profile,
                                 const uint8_t *buf, size_t avail,
                                 rm_frame_t *frame, size_t *consumed);
rm_proto_err_t rm_frame_unpack_b(const rm_wire_profile_t *profile,
                                 const uint8_t *buf, size_t avail,
                                 rm_frame_t *frame, size_t *consumed);

/* Validate without materialising a frame.  *frame_len is the consumed length. */
rm_proto_err_t rm_frame_validate_a(const rm_wire_profile_t *profile,
                                   const uint8_t *buf, size_t avail,
                                   size_t *frame_len);
rm_proto_err_t rm_frame_validate_b(const rm_wire_profile_t *profile,
                                   const uint8_t *buf, size_t avail,
                                   size_t *frame_len);

/* Generic parser: length-word nibble 1 selects B, 0 selects A, anything else
 * is invalid.  If the selected interpretation fails CRC, the other layout is
 * tried once (some vendor captures carry a B body with a zero type nibble). */
rm_proto_err_t rm_frame_parse(const rm_wire_profile_t *profile,
                              const uint8_t *buf, size_t avail,
                              rm_frame_t *frame, size_t *consumed);

#ifdef __cplusplus
}
#endif

#endif /* RM_PROTO_FRAME_H */
