#ifndef RM_PROTO_PROTOCOL_CONSTANTS_H
#define RM_PROTO_PROTOCOL_CONSTANTS_H

/*
 * Semantic names for the DJI RoboMaster wire-protocol constants.
 *
 * These values were recovered from the vendor images; the references live with
 * the codec implementations (see frame.c / rx.c / wire.c).  The macros are
 * plain compile-time constants so replacing a literal cannot change code
 * generation.
 */

/* Frame delimiter: every A/B frame starts with this byte.  The parsers also
 * tolerate a single leading garbage byte when the SOF sits at index 1. */
#define RM_PROTO_SOF 0x5Au

/* 16-bit length word that follows the SOF.
 *   bits 11..0 : payload length in bytes
 *   bits 15..12: frame type / message-type nibble (0 = A, 1 = B) */
#define RM_LEN_WORD_LENGTH_MASK 0x0FFFu
#define RM_LEN_WORD_FLAGS_SHIFT 12u
#define RM_LEN_WORD_FLAGS_MASK 0x000Fu
#define RM_LEN_WORD_TYPE_A 0x0000u
#define RM_LEN_WORD_TYPE_B (1u << RM_LEN_WORD_FLAGS_SHIFT)

/* B-frame flags byte at b_flags_off.
 *   bits 2..0: crypto mode (0 = plaintext, 2 = XTEA-CBC)
 *   bits 7..3: reserved; cleared when the vendor crypto fallback runs. */
#define RM_FRAME_B_MODE_MASK 0x07u
#define RM_FRAME_B_MODE_PLAINTEXT 0x00u
#define RM_FRAME_B_MODE_XTEA_CBC 0x02u
#define RM_FRAME_B_FLAGS_MASK 0xF8u

/* Address fields are two bytes: a type byte followed by an id byte.
 * The id byte splits into a 3-bit high part and a 5-bit low part. */
#define RM_ADDR_BROADCAST 0xFFu
#define RM_ADDR_HI_MASK 0x07u
#define RM_ADDR_ID_MASK 0x1Fu
#define RM_ADDR_HI_SHIFT 5u
#define RM_ADDR_HI_WILDCARD 0x07u
#define RM_ADDR_ID_WILDCARD 0x1Fu
#define RM_ADDR_GROUP 0xE0u /* FI group form accepted in addition to 0x1F */

/* Vendor module type bytes used in the address type field. */
#define RM_ADDR_TYPE_ARMOR 0x02u

/* Size limits and message-object header sizes (bytes). */
#define RM_MAX_FRAME_SIZE 0x200u /* largest payload accepted by the vendor */
#define RM_MSG_HEADER_SIZE_AM_PM 0x2Cu
#define RM_MSG_HEADER_SIZE_FI 0x1Cu

#endif /* RM_PROTO_PROTOCOL_CONSTANTS_H */
