#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rm/core/endian.h"
#include "rm/crypto/crc.h"
#include "rm/crypto/xtea.h"
#include "rm/proto/a5.h"
#include "rm/proto/ctx.h"
#include "rm/proto/dispatch.h"
#include "rm/proto/frame.h"
#include "rm/proto/msgpool.h"
#include "rm/proto/router.h"
#include "rm/proto/rx.h"
#include "rm/proto/transport.h"
#include "rm/proto/tx.h"
#include "rm/proto/wire.h"

static int fails;

static int check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        ++fails;
        return 0;
    }
    return 1;
}

static void dump(const char *tag, const uint8_t *p, size_t n)
{
    size_t i;

    printf("%s:", tag);
    for (i = 0u; i < n; ++i) {
        printf(" %02x", (unsigned)p[i]);
    }
    printf("\n");
}

static int bytes_eq(const uint8_t *a, const uint8_t *b, size_t n)
{
    return memcmp(a, b, n) == 0;
}

static void frame_init_a(rm_frame_t *f)
{
    memset(f, 0, sizeof(*f));
    f->kind = RM_FRAME_KIND_A;
    f->robot.type = 0x02u;
    f->robot.id = 0x00u;
    f->receiver.type = 0x12u;
    f->receiver.id = 0x34u;
    f->sender.type = 0x02u;
    f->sender.id = 0x01u;
    f->cmd = 0x0002u;
    f->seq = 0x1500u;
    f->payload[0] = 0xAAu;
    f->payload[1] = 0xBBu;
    f->payload_len = 2u;
}

static void frame_init_b(rm_frame_t *f)
{
    memset(f, 0, sizeof(*f));
    f->kind = RM_FRAME_KIND_B;
    f->robot.type = 0x02u;
    f->robot.id = 0x00u;
    f->receiver.type = 0x12u;
    f->receiver.id = 0x34u;
    f->sender.type = 0x02u;
    f->sender.id = 0x00u;
    f->cmd = 0x0002u;
    f->seq = 0x1500u;
    f->flags = 0x00u;
    f->len_flags = 0x0u;
    f->payload[0] = 0xAAu;
    f->payload[1] = 0xBBu;
    f->payload_len = 2u;
}

static void test_known_crypto(void)
{
    const uint8_t text[] = "123456789";
    uint32_t block[2] = {0x01234567u, 0x89ABCDEFu};
    const uint32_t key[4] = {0x01234567u, 0x89ABCDEFu, 0x01234567u,
                             0x89ABCDEFu};

    check(rm_crc8_calc(text, 9u, RM_CRC8_SEED) == 0xFBu, "crc8 vector");
    check(rm_crc16_calc(text, 9u, RM_CRC16_SEED) == 0xDDEDu, "crc16 vector");
    rm_xtea_block_encrypt(block, key);
    check(block[0] == 0x50F096ADu, "xtea block v0");
    check(block[1] == 0xF10F1B0Fu, "xtea block v1");
}

static void test_profile_constants(void)
{
    check(rm_wire_am.max_frame_len == 0x200u, "am max len");
    check(rm_wire_fi.max_frame_len == 0x200u, "fi max len");
    check(rm_wire_pm.max_frame_len == 0x200u, "pm max len");

    check(rm_wire_am.a_base == 0u, "am a_base");
    check(rm_wire_am.a_len_off == 1u, "am a_len");
    check(rm_wire_am.a_seq_off == 3u, "am a_seq");
    check(rm_wire_am.a_robot_off == 5u, "am a_robot");
    check(rm_wire_am.a_receiver_off == 7u, "am a_receiver");
    check(rm_wire_am.a_sender_off == 9u, "am a_sender");
    check(rm_wire_am.a_cmd_off == 11u, "am a_cmd");
    check(rm_wire_am.a_crc8_off == 13u, "am a_crc8");
    check(rm_wire_am.a_payload_off == 14u, "am a_payload");

    /* PM A offsets are AM-1 with a_base=1; wire bytes stay identical. */
    check(rm_wire_pm.a_base == 1u, "pm a_base");
    check(rm_wire_pm.a_len_off == rm_wire_am.a_len_off - 1u, "pm a_len -1");
    check(rm_wire_pm.a_seq_off == rm_wire_am.a_seq_off - 1u, "pm a_seq -1");
    check(rm_wire_pm.a_robot_off == rm_wire_am.a_robot_off - 1u,
          "pm a_robot -1");
    check(rm_wire_pm.a_receiver_off == rm_wire_am.a_receiver_off - 1u,
          "pm a_receiver -1");
    check(rm_wire_pm.a_sender_off == rm_wire_am.a_sender_off - 1u,
          "pm a_sender -1");
    check(rm_wire_pm.a_cmd_off == rm_wire_am.a_cmd_off - 1u, "pm a_cmd -1");
    check(rm_wire_pm.a_crc8_off == rm_wire_am.a_crc8_off - 1u,
          "pm a_crc8 -1");
    check(rm_wire_pm.a_payload_off == rm_wire_am.a_payload_off - 1u,
          "pm a_payload -1");

    check((rm_wire_am.b_robot_off == rm_wire_fi.b_robot_off) &&
              (rm_wire_fi.b_robot_off == rm_wire_pm.b_robot_off),
          "b robot offset shared");
    check((rm_wire_am.b_cmd_off == 13u) && (rm_wire_fi.b_cmd_off == 13u) &&
              (rm_wire_pm.b_cmd_off == 13u),
          "b cmd offset 0xd");
    check((rm_wire_am.b_payload_off == 15u) &&
              (rm_wire_fi.b_payload_off == 15u) &&
              (rm_wire_pm.b_payload_off == 15u),
          "b payload offset 0xf");
    check((rm_wire_am.b_seq_off == 10u) && (rm_wire_fi.b_seq_off == 10u) &&
              (rm_wire_pm.b_seq_off == 10u),
          "b seq offset 0xa");

    check(!rm_wire_am.a5_ext && !rm_wire_fi.a5_ext, "a5 disabled am/fi");
    check(rm_wire_pm.a5_ext, "a5 enabled pm");
    check(rm_wire_pm.a5_crc8_init == 0x00FFu, "a5 crc8 init");
    check(rm_wire_pm.a5_crc16_init == 0xFFFFu, "a5 crc16 init");
}

static void test_a_golden(void)
{
    static const uint8_t golden[18] = {
        0x5Au, 0x02u, 0x00u, 0x00u, 0x15u, 0x02u, 0x00u, 0x12u, 0x34u,
        0x02u, 0x01u, 0x02u, 0x00u, 0x38u, 0xAAu, 0xBBu, 0xCDu, 0x44u,
    };
    uint8_t buf[64];
    uint8_t shifted[sizeof(buf) + 1u];
    rm_frame_t tx;
    rm_frame_t rx;
    size_t len = 0u;
    size_t consumed = 0u;

    frame_init_a(&tx);
    check(rm_frame_pack_a(&rm_wire_am, &tx, buf, sizeof(buf), &len) ==
              RM_PROTO_OK,
          "a pack rc");
    check(len == sizeof(golden), "a pack len 18");
    if (!bytes_eq(buf, golden, sizeof(golden))) {
        dump("a got", buf, len);
        dump("a exp", golden, sizeof(golden));
        check(0, "a golden bytes");
    }

    check(rm_frame_validate_a(&rm_wire_am, buf, len, &consumed) ==
              RM_PROTO_OK,
          "a validate");
    check(consumed == sizeof(golden), "a validate consumed");
    check(rm_frame_unpack_a(&rm_wire_am, buf, len, &rx, &consumed) ==
              RM_PROTO_OK,
          "a unpack rc");
    check(rx.kind == RM_FRAME_KIND_A, "a kind");
    check(rx.seq == 0x1500u, "a seq");
    check(rx.robot.type == 0x02u && rx.robot.id == 0x00u, "a robot");
    check(rx.receiver.type == 0x12u && rx.receiver.id == 0x34u, "a receiver");
    check(rx.sender.type == 0x02u && rx.sender.id == 0x01u, "a sender");
    check(rx.cmd == 0x0002u, "a cmd");
    check(rx.len_flags == 0u, "a len flags");
    check(rx.payload_len == 2u && rx.payload[0] == 0xAAu &&
              rx.payload[1] == 0xBBu,
          "a payload");
    check(consumed == sizeof(golden), "a consumed");

    /* 0x5A at byte 1: one leading byte must be tolerated and consumed. */
    shifted[0] = 0xEEu;
    memcpy(&shifted[1], golden, sizeof(golden));
    rx.kind = RM_FRAME_KIND_B;
    consumed = 0u;
    check(rm_frame_unpack_a(&rm_wire_am, shifted, sizeof(shifted), &rx,
                            &consumed) == RM_PROTO_OK,
          "a unpack shifted rc");
    check(consumed == sizeof(golden) + 1u, "a shifted consumed");
    check(rx.cmd == 0x0002u && rx.payload_len == 2u, "a shifted fields");

    /* No 0x5A at byte 0 or 1. */
    buf[0] = 0x00u;
    buf[1] = 0x00u;
    check(rm_frame_unpack_a(&rm_wire_am, buf, 8u, &rx, &consumed) ==
              RM_PROTO_ERR_NO_FRAME,
          "a no header");

    /* Length 0x201 must be rejected before any CRC/body access. */
    {
        uint8_t bad[4] = {0x5Au, 0x01u, 0x02u, 0x00u};
        uint8_t bad_type[4] = {0x5Au, 0x02u, 0x20u, 0x00u};

        check(rm_frame_unpack_a(&rm_wire_am, bad, sizeof(bad), &rx,
                                &consumed) == RM_PROTO_ERR_TOO_LARGE,
              "a len 0x201 rejected");
        check(rm_frame_validate_a(&rm_wire_am, bad, sizeof(bad), &consumed) ==
                  RM_PROTO_ERR_TOO_LARGE,
              "a validate len 0x201 rejected");
        check(rm_frame_unpack_b(&rm_wire_am, bad, sizeof(bad), &rx,
                                &consumed) == RM_PROTO_ERR_TOO_LARGE,
              "b len 0x201 rejected");
        check(rm_frame_parse(&rm_wire_am, bad, sizeof(bad), &rx,
                             &consumed) == RM_PROTO_ERR_TOO_LARGE,
              "parse len 0x201 rejected");
        /* length word 0x2002: len=2, type nibble 2 -> invalid type. */
        check(rm_frame_parse(&rm_wire_am, bad_type, sizeof(bad_type), &rx,
                             &consumed) == RM_PROTO_ERR_INVALID,
              "parse bad type nibble");
    }
}

static void test_a_crc_failures(void)
{
    uint8_t buf[64];
    rm_frame_t tx;
    rm_frame_t rx;
    size_t len = 0u;
    size_t consumed = 0u;

    frame_init_a(&tx);
    check(rm_frame_pack_a(&rm_wire_am, &tx, buf, sizeof(buf), &len) ==
              RM_PROTO_OK,
          "a crc pack");
    buf[13] ^= 0x01u;
    check(rm_frame_unpack_a(&rm_wire_am, buf, len, &rx, &consumed) ==
              RM_PROTO_ERR_CRC8,
          "a crc8 fail");

    check(rm_frame_pack_a(&rm_wire_am, &tx, buf, sizeof(buf), &len) ==
              RM_PROTO_OK,
          "a crc pack 2");
    buf[len - 1u] ^= 0x01u;
    check(rm_frame_unpack_a(&rm_wire_am, buf, len, &rx, &consumed) ==
              RM_PROTO_ERR_CRC16,
          "a crc16 fail");
    check(rm_frame_unpack_a(&rm_wire_am, buf, len - 1u, &rx, &consumed) ==
              RM_PROTO_ERR_SHORT,
          "a short frame");
}

static void test_b_golden(void)
{
    static const uint8_t golden[19] = {
        0x5Au, 0x02u, 0x00u, 0x15u, 0x02u, 0x00u, 0x12u, 0x34u,
        0x02u, 0x00u, 0x00u, 0x15u, 0x00u, 0x02u, 0x00u, 0xAAu,
        0xBBu, 0x88u, 0x95u,
    };
    uint8_t buf[64];
    rm_frame_t tx;
    rm_frame_t rx;
    size_t len = 0u;
    size_t consumed = 0u;
    uint8_t shifted[sizeof(buf) + 1u];

    frame_init_b(&tx);
    check(rm_frame_pack_b(&rm_wire_am, &tx, buf, sizeof(buf), &len) ==
              RM_PROTO_OK,
          "b pack rc");
    check(len == sizeof(golden), "b pack len 19");
    if (!bytes_eq(buf, golden, sizeof(golden))) {
        dump("b got", buf, len);
        dump("b exp", golden, sizeof(golden));
        check(0, "b golden bytes");
    }

    check(rm_frame_validate_b(&rm_wire_am, buf, len, &consumed) ==
              RM_PROTO_OK,
          "b validate");
    check(consumed == sizeof(golden), "b validate consumed");
    check(rm_frame_unpack_b(&rm_wire_am, buf, len, &rx, &consumed) ==
              RM_PROTO_OK,
          "b unpack rc");
    check(rx.kind == RM_FRAME_KIND_B, "b kind");
    check(rx.seq == 0x1500u, "b seq");
    check(rx.robot.type == 0x02u && rx.robot.id == 0x00u, "b robot");
    check(rx.receiver.type == 0x12u && rx.receiver.id == 0x34u, "b receiver");
    check(rx.sender.type == 0x02u && rx.sender.id == 0x00u, "b sender");
    check(rx.cmd == 0x0002u, "b cmd");
    check(rx.flags == 0x00u, "b flags");
    check(rx.payload_len == 2u && rx.payload[0] == 0xAAu &&
              rx.payload[1] == 0xBBu,
          "b payload");
    check(consumed == sizeof(golden), "b consumed");

    /* Generic parser: captured B body has a zero type nibble, so it must fall
     * back from the A interpretation to B. */
    memset(&rx, 0, sizeof(rx));
    consumed = 0u;
    check(rm_frame_parse(&rm_wire_am, buf, len, &rx, &consumed) ==
              RM_PROTO_OK,
          "parse captured b rc");
    check(rx.kind == RM_FRAME_KIND_B, "parse captured b kind");
    check(consumed == sizeof(golden), "parse captured b consumed");

    /* 0x5A at byte 1. */
    shifted[0] = 0x00u;
    memcpy(&shifted[1], golden, sizeof(golden));
    check(rm_frame_unpack_b(&rm_wire_am, shifted, sizeof(shifted), &rx,
                            &consumed) == RM_PROTO_OK,
          "b unpack shifted rc");
    check(consumed == sizeof(golden) + 1u, "b shifted consumed");

    /* Typed A decoder must reject the B body. */
    check(rm_frame_unpack_a(&rm_wire_am, buf, len, &rx, &consumed) !=
              RM_PROTO_OK,
          "a decoder rejects b body");
}

static void test_b_encrypted_roundtrip(void)
{
    uint8_t plain[64];
    uint8_t crypt[64];
    rm_frame_t tx;
    rm_frame_t rx;
    rm_frame_t plain_frame;
    size_t plain_len = 0u;
    size_t crypt_len = 0u;
    size_t consumed = 0u;

    frame_init_b(&tx);
    tx.flags = 0x02u; /* XTEA-CBC, vendor trigger */
    tx.len_flags = 0x1u;
    plain_frame = tx;
    plain_frame.flags = 0x00u;

    check(rm_frame_pack_b(&rm_wire_am, &plain_frame, plain, sizeof(plain),
                          &plain_len) == RM_PROTO_OK,
          "b plain pack");
    check(rm_frame_pack_b(&rm_wire_am, &tx, crypt, sizeof(crypt),
                          &crypt_len) == RM_PROTO_OK,
          "b crypt pack");
    check(plain_len == crypt_len, "b same length");
    check(crypt[0] == 0x5Au, "b crypt 5a");
    check((crypt[12] & 0x07u) == 0x02u, "b crypt flag 2");
    check(((uint16_t)(crypt[2] >> 4)) == 0x1u, "b type nibble 1");
    check(memcmp(&plain[13], &crypt[13], plain_len - 13u) != 0,
          "b cmd+payload encrypted");
    check(rm_crc8_verify(crypt, 4u), "b crypt header crc8");
    check(rm_crc16_verify(crypt, crypt_len), "b crypt crc16");

    check(rm_frame_unpack_b(&rm_wire_am, crypt, crypt_len, &rx, &consumed) ==
              RM_PROTO_OK,
          "b crypt unpack");
    check(consumed == crypt_len, "b crypt consumed");
    check(rx.cmd == tx.cmd, "b crypt cmd restored");
    check(rx.payload_len == tx.payload_len, "b crypt payload len");
    check(memcmp(rx.payload, tx.payload, tx.payload_len) == 0,
          "b crypt payload restored");
    check(rx.flags == 0x02u, "b crypt flags preserved");

    /* Generic parser selects B via the type nibble and decrypts. */
    memset(&rx, 0, sizeof(rx));
    check(rm_frame_parse(&rm_wire_am, crypt, crypt_len, &rx, &consumed) ==
              RM_PROTO_OK,
          "b crypt parse");
    check(rx.kind == RM_FRAME_KIND_B && rx.cmd == tx.cmd &&
              memcmp(rx.payload, tx.payload, tx.payload_len) == 0,
          "b crypt parse fields");
}

static void test_pm_profile(void)
{
    uint8_t am_buf[64];
    uint8_t pm_buf[64];
    rm_frame_t tx;
    rm_frame_t rx;
    size_t am_len = 0u;
    size_t pm_len = 0u;
    size_t consumed = 0u;

    frame_init_a(&tx);
    check(rm_frame_pack_a(&rm_wire_am, &tx, am_buf, sizeof(am_buf),
                          &am_len) == RM_PROTO_OK,
          "pm-vs-am am pack");
    check(rm_frame_pack_a(&rm_wire_pm, &tx, pm_buf, sizeof(pm_buf),
                          &pm_len) == RM_PROTO_OK,
          "pm pack");
    check(am_len == pm_len, "pm same length as am");
    check(bytes_eq(am_buf, pm_buf, am_len), "pm wire bytes equal am");

    check(rm_frame_unpack_a(&rm_wire_pm, pm_buf, pm_len, &rx, &consumed) ==
              RM_PROTO_OK,
          "pm unpack");
    check(rx.robot.type == 0x02u && rx.receiver.id == 0x34u &&
              rx.cmd == 0x0002u && rx.seq == 0x1500u,
          "pm unpack fields");
}

static void test_pack_limits(void)
{
    rm_frame_t tx;
    uint8_t buf[RM_PROTO_MAX_WIRE_LEN];
    size_t len = 0u;

    memset(&tx, 0, sizeof(tx));
    tx.payload_len = (uint16_t)(RM_PROTO_MAX_PAYLOAD + 1u);
    check(rm_frame_pack_a(&rm_wire_am, &tx, buf, sizeof(buf), &len) ==
              RM_PROTO_ERR_TOO_LARGE,
          "pack rejects >0x200");
    check(rm_frame_pack_b(&rm_wire_am, &tx, buf, sizeof(buf), &len) ==
              RM_PROTO_ERR_TOO_LARGE,
          "pack b rejects >0x200");

    tx.payload_len = (uint16_t)RM_PROTO_MAX_PAYLOAD;
    check(rm_frame_pack_a(&rm_wire_am, &tx, buf, sizeof(buf), &len) ==
              RM_PROTO_OK,
          "pack max payload ok");
    check(len == (size_t)RM_PROTO_MAX_PAYLOAD + 16u, "a max frame len");
    check(rm_frame_pack_b(&rm_wire_am, &tx, buf, sizeof(buf), &len) ==
              RM_PROTO_OK,
          "pack b max payload ok");
    check(len == (size_t)RM_PROTO_MAX_PAYLOAD + 17u, "b max frame len");

    /* Too-small destination. */
    tx.payload_len = 2u;
    check(rm_frame_pack_a(&rm_wire_am, &tx, buf, 4u, &len) ==
              RM_PROTO_ERR_TOO_LARGE,
          "pack small cap rejected");
}

static int dispatch_hits;

static int dispatch_handler(void *ctx, const rm_frame_t *frame)
{
    int *hits = (int *)ctx;

    (void)frame;
    if (hits != NULL) {
        ++(*hits);
    }
    return RM_PROTO_OK;
}

static void test_dispatch(void)
{
    static const rm_cmd_entry_t table[] = {
        {0x0004u, 0u, 4u, dispatch_handler, RM_CMD_FLAG_NONE},
        {0x0080u, 0u, 2u, dispatch_handler, RM_CMD_FLAG_ACK},
        {0x1500u, 2u, 2u, dispatch_handler, RM_CMD_FLAG_NONE},
    };
    static const rm_cmd_entry_t unsorted[] = {
        {0x0080u, 0u, 2u, dispatch_handler, RM_CMD_FLAG_NONE},
        {0x0004u, 0u, 4u, dispatch_handler, RM_CMD_FLAG_NONE},
    };
    rm_frame_t frame;
    const rm_cmd_entry_t *entry;

    entry = rm_dispatch_find(table, RM_ARRAY_SIZE(table), 0x0080u);
    check(entry == &table[1], "dispatch find hit");
    check(rm_dispatch_find(table, RM_ARRAY_SIZE(table), 0x0099u) == NULL,
          "dispatch find miss");
    check(rm_dispatch_find(table, 0u, 0x0080u) == NULL, "dispatch empty");

    memset(&frame, 0, sizeof(frame));
    frame.cmd = 0x0080u;
    frame.payload_len = 1u;
    dispatch_hits = 0;
    check(rm_dispatch_invoke(table, RM_ARRAY_SIZE(table), &dispatch_hits,
                             &frame) == RM_PROTO_OK,
          "dispatch invoke hit");
    check(dispatch_hits == 1, "dispatch handler called");

    frame.cmd = 0x0099u;
    check(rm_dispatch_invoke(table, RM_ARRAY_SIZE(table), &dispatch_hits,
                             &frame) == RM_PROTO_ERR_NO_HANDLER,
          "dispatch no handler 0x10");

    frame.cmd = 0x1500u;
    frame.payload_len = 1u;
    check(rm_dispatch_invoke(table, RM_ARRAY_SIZE(table), &dispatch_hits,
                             &frame) == RM_PROTO_ERR_INVALID,
          "dispatch min len 0x1c");
    frame.payload_len = 3u;
    check(rm_dispatch_invoke(table, RM_ARRAY_SIZE(table), &dispatch_hits,
                             &frame) == RM_PROTO_ERR_INVALID,
          "dispatch max len 0x1c");
    frame.payload_len = 2u;
    check(rm_dispatch_invoke(table, RM_ARRAY_SIZE(table), &dispatch_hits,
                             &frame) == RM_PROTO_OK,
          "dispatch exact len");

    check(rm_dispatch_table_is_sorted(table, RM_ARRAY_SIZE(table)),
          "dispatch sorted");
    check(!rm_dispatch_table_is_sorted(unsorted, RM_ARRAY_SIZE(unsorted)),
          "dispatch unsorted detected");
}

static void test_router(void)
{
    static const rm_local_addr_t local = {0x02u, 0x25u}; /* hi=1, lo=5 */

    check(!rm_router_accept(NULL, NULL), "router null");

    check(rm_router_accept(&local, &(rm_addr_t){0xFFu, 0x25u}),
          "router broadcast type");
    check(rm_router_accept(&local, &(rm_addr_t){0x02u, 0x25u}),
          "router exact");
    check(rm_router_accept(&local, &(rm_addr_t){0x02u, 0xFFu}),
          "router id hi 7 lo 1f");
    check(rm_router_accept(&local, &(rm_addr_t){0x02u, 0xE5u}),
          "router id hi 7 lo match");
    check(rm_router_accept(&local, &(rm_addr_t){0x02u, 0x3Fu}),
          "router id same hi lo 1f");
    check(!rm_router_accept(&local, &(rm_addr_t){0x03u, 0x25u}),
          "router wrong type");
    check(!rm_router_accept(&local, &(rm_addr_t){0x02u, 0x05u}),
          "router wrong id hi");
    check(!rm_router_accept(&local, &(rm_addr_t){0x02u, 0x21u}),
          "router wrong id lo");
    check(!rm_router_accept(&local, &(rm_addr_t){0xFFu, 0x00u}),
          "router broadcast type still filters id");

    {
        rm_frame_t frame;

        memset(&frame, 0, sizeof(frame));
        frame.receiver.type = 0x02u;
        frame.receiver.id = 0x25u;
        check(rm_router_accept_frame(&local, &frame), "router frame accept");
        frame.receiver.id = 0x00u;
        check(!rm_router_accept_frame(&local, &frame),
              "router frame reject");
    }
}

static void test_msgpool(void)
{
    uint8_t arena[2048];
    uint8_t small[256];
    rm_msgpool_t pool;
    rm_msgpool_t small_pool;
    rm_msg_t *msg = NULL;
    rm_msg_t *msg2 = NULL;
    rm_proto_err_t rc;
    size_t i;
    bool got_empty = false;

    check(rm_msgpool_init(&pool, arena, sizeof(arena), RM_MSG_HDR_SIZE_AM) ==
              RM_PROTO_OK,
          "pool init am");
    check(rm_msgpool_init(&small_pool, small, sizeof(small),
                          RM_MSG_HDR_SIZE_FI) == RM_PROTO_OK,
          "pool init fi");
    check(rm_msgpool_init(&small_pool, small, sizeof(small), 0x20u) ==
              RM_PROTO_ERR_INVALID,
          "pool bad header");

    rc = rm_msgpool_alloc(&pool, 0x200u, &msg);
    check(rc == RM_PROTO_OK && msg != NULL, "pool alloc max payload");
    check(msg->len == 0x200u, "pool msg len");
    check(msg->seq == 1u, "pool seq 1");
    check(rm_msgpool_payload(&pool, msg) == ((uint8_t *)msg + 0x2Cu),
          "pool payload after 0x2c header");
    check(!rm_msg_expired(msg, 1999u), "pool fresh at 1999");
    check(rm_msg_expired(msg, 2000u), "pool timeout at 2000");
    rm_msg_touch(msg, 1000u);
    check(!rm_msg_expired(msg, 2999u), "pool touch 1999");
    check(rm_msg_expired(msg, 3000u), "pool touch 2000");
    rm_msg_touch(msg, 0xFFFFFF00u);
    check(!rm_msg_expired(msg, 0x00000100u), "pool timeout wrap false");
    check(rm_msg_expired(msg, 0x000006D0u), "pool timeout wrap true");
    check(rm_msgpool_alloc(&pool, 0x201u, &msg2) ==
              RM_PROTO_ERR_TOO_LARGE,
          "pool oversize 0x1f");
    msg2 = NULL;
    rm_msgpool_free(&pool, msg);
    check(rm_msgpool_alloc(&pool, 0x200u, &msg2) == RM_PROTO_OK &&
              msg2 != NULL,
          "pool realloc after free");
    rm_msgpool_free(&pool, msg2);

    /* Fill the small FI pool until the allocator reports 0x0F. */
    for (i = 0u; i < 64u; ++i) {
        rc = rm_msgpool_alloc(&small_pool, 0x40u, &msg2);
        if (rc == RM_PROTO_ERR_POOL_EMPTY) {
            got_empty = true;
            break;
        }
        if (rc != RM_PROTO_OK) {
            break;
        }
        check(rm_msgpool_payload(&small_pool, msg2) ==
                  ((uint8_t *)msg2 + 0x1Cu),
              "pool fi payload after 0x1c header");
        rm_msgpool_free(&small_pool, msg2);
        break;
    }
    check(got_empty || (i < 64u), "pool small probe");
    /* With every block freed the pool must accept again, then drain to 0x0F. */
    rc = RM_PROTO_OK;
    for (i = 0u; (i < 64u) && (rc == RM_PROTO_OK); ++i) {
        rc = rm_msgpool_alloc(&small_pool, 0x40u, &msg2);
        if (rc == RM_PROTO_OK) {
            msg = msg2;
        }
    }
    check(rc == RM_PROTO_ERR_POOL_EMPTY, "pool empty 0x0f");
    if (rc == RM_PROTO_ERR_POOL_EMPTY) {
        rm_msgpool_free(&small_pool, msg);
        check(rm_msgpool_alloc(&small_pool, 0x40u, &msg2) == RM_PROTO_OK,
              "pool free enables alloc");
        rm_msgpool_free(&small_pool, msg2);
    }
}

static void test_mock_transport(void)
{
    rm_mock_transport_t mock;
    uint8_t out[64];
    const uint8_t one[5] = {1u, 2u, 3u, 4u, 5u};
    const uint8_t two[3] = {9u, 8u, 7u};
    size_t n;
    size_t i;

    rm_mock_transport_init(&mock);
    check(rm_mock_transport_pending(&mock) == 0u, "mock empty");
    check(rm_transport_send(&mock.base, one, sizeof(one)) == RM_OK,
          "mock send");
    check(rm_mock_transport_pending(&mock) == 1u, "mock pending 1");
    n = rm_transport_read(&mock.base, out, sizeof(out));
    check(n == sizeof(one) && bytes_eq(out, one, n), "mock read fifo");
    check(rm_mock_transport_pending(&mock) == 0u, "mock drained");

    check(rm_transport_send(&mock.base, one, sizeof(one)) == RM_OK,
          "mock send 1");
    check(rm_transport_send(&mock.base, two, sizeof(two)) == RM_OK,
          "mock send 2");
    n = rm_transport_read(&mock.base, out, sizeof(out));
    check(n == sizeof(one) && bytes_eq(out, one, n), "mock order first");
    n = rm_transport_read(&mock.base, out, sizeof(out));
    check(n == sizeof(two) && bytes_eq(out, two, n), "mock order second");

    for (i = 0u; i < (size_t)RM_MOCK_TRANSPORT_DEPTH; ++i) {
        check(rm_transport_send(&mock.base, two, sizeof(two)) == RM_OK,
              "mock fill");
    }
    check(rm_transport_send(&mock.base, two, sizeof(two)) ==
              RM_ERR_OVERFLOW,
          "mock overflow");
    check(mock.overflow == 1u, "mock overflow count");
}

static void test_fi_can_transport(void)
{
    static const uint8_t golden[19] = {
        0x5Au, 0x02u, 0x00u, 0x15u, 0x02u, 0x00u, 0x12u, 0x34u,
        0x02u, 0x00u, 0x00u, 0x15u, 0x00u, 0x02u, 0x00u, 0xAAu,
        0xBBu, 0x88u, 0x95u,
    };
    rm_fi_can_transport_t can;
    rm_can_frame_t frame;
    uint8_t desc[RM_FI_CAN_DESC_SIZE];
    uint8_t out[64];
    uint8_t data[20];
    size_t off;
    size_t total;
    size_t frame_idx;
    size_t n;
    size_t i;

    for (i = 0u; i < sizeof(data); ++i) {
        data[i] = (uint8_t)(0x40u + i);
    }
    rm_fi_can_transport_init(&can, &rm_wire_am, 0x123u, 0x456u);
    check(rm_transport_send(&can.base, data, sizeof(data)) == RM_OK,
          "fi send rc");
    check(can.tx_count == 3u, "fi send 3 can frames");
    for (frame_idx = 0u; frame_idx < can.tx_count; ++frame_idx) {
        check(can.tx[frame_idx].id == 0x456u, "fi tx id");
    }
    check(can.tx[0].dlc == 8u && can.tx[1].dlc == 8u && can.tx[2].dlc == 4u,
          "fi tx dlc 8/8/4");
    check(bytes_eq(can.tx[0].data, &data[0], 8u), "fi tx chunk 0");
    check(bytes_eq(can.tx[1].data, &data[8], 8u), "fi tx chunk 1");
    check(bytes_eq(can.tx[2].data, &data[16], 4u), "fi tx chunk 2");

    /* The HAL-facing consumer drains fragments and reports completions. */
    check(rm_fi_can_transport_take(&can, &frame) == RM_OK, "fi take frame");
    check(frame.dlc == 8u && can.tx_count == 2u, "fi take advances queue");
    rm_fi_can_transport_complete(&can, 1u);
    check(rm_transport_take_completed(&can.base) == 1u,
          "fi completion reported");
    check(rm_transport_take_completed(&can.base) == 0u,
          "fi completion consumed once");

    /* Descriptor round-trip: dest@+0, DLC@+0xA, data@+0xB. */
    frame.id = 0x123u;
    frame.dlc = 8u;
    memcpy(frame.data, golden, 8u);
    rm_fi_can_desc_from_frame(&frame, desc);
    check(rm_get_le32(&desc[0]) == 0x123u, "desc id at +0");
    check(desc[0xAu] == 8u, "desc dlc at +0xa");
    check(bytes_eq(&desc[0xBu], golden, 8u), "desc data at +0xb");
    check(rm_fi_can_desc_to_frame(desc, &frame) == RM_OK, "desc decode rc");
    check(frame.id == 0x123u && frame.dlc == 8u, "desc decode fields");

    /* Reassemble the B golden frame from <=8 byte CAN payloads. */
    off = 0u;
    while (off < sizeof(golden)) {
        size_t chunk = sizeof(golden) - off;

        if (chunk > (size_t)RM_CAN_DATA_MAX) {
            chunk = (size_t)RM_CAN_DATA_MAX;
        }
        frame.id = 0x123u;
        frame.dlc = (uint8_t)chunk;
        memset(frame.data, 0, sizeof(frame.data));
        memcpy(frame.data, &golden[off], chunk);
        rm_fi_can_desc_from_frame(&frame, desc);
        check(rm_fi_can_transport_receive(&can, desc) == RM_OK,
              "fi receive chunk");
        off += chunk;
    }
    total = 0u;
    while ((n = rm_transport_read(&can.base, &out[total],
                                  sizeof(out) - total)) != 0u) {
        total += n;
        if (total == sizeof(golden)) {
            break;
        }
    }
    check(total == sizeof(golden), "fi reassembled length");
    check(bytes_eq(out, golden, sizeof(golden)), "fi reassembled bytes");
    check(out[0] == 0x5Au, "fi no wire prefix");
    {
        rm_frame_t rx;

        check(rm_frame_unpack_b(&rm_wire_am, out, total, &rx, &n) ==
                  RM_PROTO_OK,
              "fi stream unpack b");
        check(rx.cmd == 0x0002u && rx.receiver.id == 0x34u,
              "fi stream fields");
    }

    /* Frames for another CAN id are filtered, not appended. */
    frame.id = 0x999u;
    frame.dlc = 8u;
    memcpy(frame.data, golden, 8u);
    rm_fi_can_desc_from_frame(&frame, desc);
    check(rm_fi_can_transport_receive(&can, desc) == RM_ERR_NOT_FOUND,
          "fi other id ignored");
    check(can.rx_other_id == 1u, "fi other id count");
    check(rm_transport_read(&can.base, out, sizeof(out)) == 0u,
          "fi no data after other id");
}

int main(void)
{
    test_known_crypto();
    test_profile_constants();
    test_a_golden();
    test_a_crc_failures();
    test_b_golden();
    test_b_encrypted_roundtrip();
    test_pm_profile();
    test_pack_limits();
    test_dispatch();
    test_router();
    test_msgpool();
    test_mock_transport();
    test_fi_can_transport();

    printf("proto: %s (%d failures)\n",
           fails == 0 ? "PASS" : "FAIL", fails);
    return fails == 0 ? 0 : 1;
}
