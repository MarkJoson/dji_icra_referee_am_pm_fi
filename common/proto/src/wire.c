#include "rm/proto/wire.h"

#include "rm/proto/protocol_constants.h"

/*
 * Field offsets recovered from the vendor images:
 *   AM A-frame pack 08008580, AM B-frame pack 0800861a,
 *   AM parser 0800c508, FI pack 08005f96/0800605e, PM pack 08023566/0802360c.
 *
 * PM A offsets are the AM values minus one with a_base = 1, matching the
 * vendor convention where the header pointer has already advanced past 0x5A.
 */
const rm_wire_profile_t rm_wire_am = {
    .a_base = 0u,
    .a_len_off = 1u,
    .a_seq_off = 3u,
    .a_robot_off = 5u,
    .a_receiver_off = 7u,
    .a_sender_off = 9u,
    .a_cmd_off = 11u,
    .a_crc8_off = 13u,
    .a_payload_off = 14u,

    .b_len_off = 1u,
    .b_crc8_off = 3u,
    .b_robot_off = 4u,
    .b_receiver_off = 6u,
    .b_sender_off = 8u,
    .b_seq_off = 10u,
    .b_flags_off = 12u,
    .b_cmd_off = 13u,
    .b_payload_off = 15u,

    .max_frame_len = RM_MAX_FRAME_SIZE,
    .a5_ext = false,
    .a5_crc8_init = 0u,
    .a5_crc16_init = 0u,
};

/* FI uses the same A/B byte layouts; only the transport (CAN framing) differs. */
const rm_wire_profile_t rm_wire_fi = {
    .a_base = 0u,
    .a_len_off = 1u,
    .a_seq_off = 3u,
    .a_robot_off = 5u,
    .a_receiver_off = 7u,
    .a_sender_off = 9u,
    .a_cmd_off = 11u,
    .a_crc8_off = 13u,
    .a_payload_off = 14u,

    .b_len_off = 1u,
    .b_crc8_off = 3u,
    .b_robot_off = 4u,
    .b_receiver_off = 6u,
    .b_sender_off = 8u,
    .b_seq_off = 10u,
    .b_flags_off = 12u,
    .b_cmd_off = 13u,
    .b_payload_off = 15u,

    .max_frame_len = RM_MAX_FRAME_SIZE,
    .a5_ext = false,
    .a5_crc8_init = 0u,
    .a5_crc16_init = 0u,
};

/* PM A offsets are AM-1 (a_base compensates); B offsets are identical. */
const rm_wire_profile_t rm_wire_pm = {
    .a_base = 1u,
    .a_len_off = 0u,
    .a_seq_off = 2u,
    .a_robot_off = 4u,
    .a_receiver_off = 6u,
    .a_sender_off = 8u,
    .a_cmd_off = 10u,
    .a_crc8_off = 12u,
    .a_payload_off = 13u,

    .b_len_off = 1u,
    .b_crc8_off = 3u,
    .b_robot_off = 4u,
    .b_receiver_off = 6u,
    .b_sender_off = 8u,
    .b_seq_off = 10u,
    .b_flags_off = 12u,
    .b_cmd_off = 13u,
    .b_payload_off = 15u,

    .max_frame_len = RM_MAX_FRAME_SIZE,
    .a5_ext = true,
    .a5_crc8_init = 0x00FFu,
    .a5_crc16_init = 0xFFFFu,
};
