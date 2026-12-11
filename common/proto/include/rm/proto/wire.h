#ifndef RM_PROTO_WIRE_H
#define RM_PROTO_WIRE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * One wire codec, three configuration profiles (AM / FI / PM).
 *
 * A-frame offsets are applied as `frame + a_base + a_*_off`.  AM and FI use
 * a_base = 0.  The PM profile follows the vendor's internal convention: its
 * A-frame fields were recovered relative to the header pointer after the
 * leading 0x5A byte, so every PM A offset is the AM offset minus one and
 * a_base = 1.  The resulting bytes on the wire are identical to AM.
 *
 * The vendor FI 20-byte CAN object is a *local* receive descriptor (CAN ID,
 * flags, DLC, data) assembled by the CAN transport.  It is not a wire header
 * and deliberately has no field in this profile.
 */
typedef struct rm_wire_profile {
    /* A-frame field offsets, relative to the frame byte at a_base. */
    uint8_t a_base;
    uint8_t a_len_off;      /* 16-bit length word: bits 11..0 length, 15..12 flags */
    uint8_t a_seq_off;
    uint8_t a_robot_off;    /* type at +0, id at +1 */
    uint8_t a_receiver_off; /* type at +0, id at +1 */
    uint8_t a_sender_off;   /* type at +0, id at +1 */
    uint8_t a_cmd_off;      /* 16-bit little-endian */
    uint8_t a_crc8_off;     /* CRC8 covers [0, a_crc8_off) */
    uint8_t a_payload_off;

    /* B-frame field offsets, relative to the 0x5A byte (same in all modules). */
    uint8_t b_len_off;      /* 16-bit length word */
    uint8_t b_crc8_off;     /* CRC8 covers [0, b_crc8_off) */
    uint8_t b_robot_off;    /* type at +0, id at +1 */
    uint8_t b_receiver_off; /* type at +0, id at +1 */
    uint8_t b_sender_off;   /* type at +0, id at +1 */
    uint8_t b_seq_off;      /* 16-bit little-endian */
    uint8_t b_flags_off;    /* crypto/extension flags; low 3 bits == 2 -> XTEA-CBC */
    uint8_t b_cmd_off;      /* 16-bit little-endian, also encrypted when flags == 2 */
    uint8_t b_payload_off;

    uint16_t max_frame_len; /* 12-bit length limit; vendor rejects > 0x200 */
    bool a5_ext;            /* PM only: 0xA5 CAN extension frame exists */
    uint16_t a5_crc8_init;  /* PM A5 CRC8 seed: 0xFF */
    uint16_t a5_crc16_init; /* PM A5 CRC16 seed: 0xFFFF */
} rm_wire_profile_t;

extern const rm_wire_profile_t rm_wire_am;
extern const rm_wire_profile_t rm_wire_fi;
extern const rm_wire_profile_t rm_wire_pm;

/* Payload limit of the 12-bit length field (vendor: reject > 0x200). */
#define RM_PROTO_MAX_PAYLOAD 0x200u
#define RM_PROTO_MAX_FRAME_LEN 0x200u

/* Largest complete frame buffer: B header (15) + max payload + CRC16 (2),
 * plus one tolerated leading byte when 0x5A sits at index 1. */
#define RM_PROTO_MAX_WIRE_LEN (RM_PROTO_MAX_PAYLOAD + 0x12u)

/* Protocol message lifetime used by the message pool / retransmit bookkeeping. */
#define RM_PROTO_MSG_TIMEOUT_MS 2000u

/* Message object header sizes: AM/PM 0x2C, FI 0x1C, payload follows the header. */
#define RM_MSG_HDR_SIZE_AM 0x2Cu
#define RM_MSG_HDR_SIZE_PM 0x2Cu
#define RM_MSG_HDR_SIZE_FI 0x1Cu

/*
 * Message-level status codes, kept as positive values because these are the
 * codes exchanged/dispatched by the vendor protocol objects.  They are not
 * rm_err_t (which is reserved for the OSAL/HAL layer).
 */
#define RM_PROTO_OK 0
#define RM_PROTO_ERR_NO_FRAME 0x01  /* no 0x5A at byte 0 or byte 1 */
#define RM_PROTO_ERR_SHORT 0x02     /* frame not fully buffered (local extension) */
#define RM_PROTO_ERR_ADDR_FILTER 0x0C /* receiver address not accepted */
#define RM_PROTO_ERR_POOL_EMPTY 0x0F
#define RM_PROTO_ERR_CRYPTO_MODE 0x0D /* unsupported B-frame crypto mode */
#define RM_PROTO_ERR_NO_HANDLER 0x10
#define RM_PROTO_ERR_NO_OBJECT 0x17
#define RM_PROTO_ERR_CRYPTO 0x19
#define RM_PROTO_ERR_INVALID 0x1C
#define RM_PROTO_ERR_CRC8 0x1D
#define RM_PROTO_ERR_CRC16 0x1E
#define RM_PROTO_ERR_TOO_LARGE 0x1F

typedef int rm_proto_err_t;

#ifdef __cplusplus
}
#endif

#endif /* RM_PROTO_WIRE_H */
