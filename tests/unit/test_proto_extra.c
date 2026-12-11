#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rm/proto/a5.h"
#include "rm/proto/ctx.h"
#include "rm/proto/dispatch.h"
#include "rm/proto/frame.h"
#include "rm/proto/msgpool.h"
#include "rm/proto/rx.h"
#include "rm/proto/transport.h"
#include "rm/proto/tx.h"
#include "rm/proto/wire.h"

static int failures;

static int check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        failures++;
        return 0;
    }
    return 1;
}

static const uint8_t k_frame_a[18] = {
    0x5Au, 0x02u, 0x00u, 0x00u, 0x15u, 0x02u, 0x00u, 0x12u, 0x34u,
    0x02u, 0x01u, 0x02u, 0x00u, 0x38u, 0xAAu, 0xBBu, 0xCDu, 0x44u,
};

static const uint8_t k_frame_b[19] = {
    0x5Au, 0x02u, 0x00u, 0x15u, 0x02u, 0x00u, 0x12u, 0x34u, 0x02u, 0x00u,
    0x00u, 0x15u, 0x00u, 0x02u, 0x00u, 0xAAu, 0xBBu, 0x88u, 0x95u,
};

static int rx_count;
static uint16_t rx_last_cmd;
static uint16_t rx_last_len;

static void rx_cb(void *ctx, const rm_frame_t *frame)
{
    (void)ctx;
    rx_count++;
    rx_last_cmd = frame->cmd;
    rx_last_len = frame->payload_len;
}

static int handler_calls;
static int test_handler(void *ctx, const rm_frame_t *frame)
{
    (void)ctx;
    (void)frame;
    handler_calls++;
    return RM_PROTO_OK;
}

static void test_a5(void)
{
    rm_a5_frame_t tx;
    rm_a5_frame_t rx;
    uint8_t buf[RM_A5_MAX_FRAME_LEN];
    size_t len = 0u;
    size_t consumed = 0u;

    memset(&tx, 0, sizeof(tx));
    tx.seq = 0x5Au;
    tx.cmd = 0x1807u;
    tx.payload_len = 3u;
    tx.payload[0] = 1u;
    tx.payload[1] = 2u;
    tx.payload[2] = 3u;

    check(rm_a5_pack(&tx, buf, sizeof(buf), &len) == RM_PROTO_OK, "a5 pack");
    check(len == 12u, "a5 len");
    check(rm_a5_unpack(buf, len, &rx, &consumed) == RM_PROTO_OK, "a5 unpack");
    check(consumed == len, "a5 consumed");
    check(rx.seq == tx.seq && rx.cmd == tx.cmd && rx.payload_len == 3u,
          "a5 fields");
    check(memcmp(rx.payload, tx.payload, 3u) == 0, "a5 payload");

    buf[4] ^= 0x01u;
    check(rm_a5_validate(buf, len, &consumed) == RM_PROTO_ERR_CRC8,
          "a5 crc8 reject");
    buf[4] ^= 0x01u;
    buf[len - 1u] ^= 0x01u;
    check(rm_a5_validate(buf, len, &consumed) == RM_PROTO_ERR_CRC16,
          "a5 crc16 reject");
}

static void test_rx_stream(void)
{
    rm_proto_rx_t rx;
    size_t i;

    memset(&rx, 0, sizeof(rx));
    check(rm_proto_rx_init(&rx, &rm_wire_am, rx_cb, NULL) == RM_PROTO_OK,
          "rx init");
    rx_count = 0;
    for (i = 0u; i < sizeof(k_frame_a); ++i) {
        check(rm_proto_rx_feed(&rx, &k_frame_a[i], 1u) == RM_PROTO_OK,
              "rx feed byte");
    }
    check(rx_count == 1, "rx one A frame");
    check(rx_last_cmd == 0x0002u && rx_last_len == 2u, "rx A fields");

    rx_count = 0;
    check(rm_proto_rx_feed(&rx, k_frame_b, sizeof(k_frame_b)) == RM_PROTO_OK,
          "rx feed B");
    check(rx_count == 1, "rx one B frame");

    rx_count = 0;
    check(rm_proto_rx_feed(&rx, k_frame_a, sizeof(k_frame_a)) == RM_PROTO_OK,
          "rx feed A1");
    check(rm_proto_rx_feed(&rx, k_frame_b, sizeof(k_frame_b)) == RM_PROTO_OK,
          "rx feed B2");
    check(rx_count == 2, "rx back-to-back");

    {
        uint8_t junk[5] = {0x00u, 0x11u, 0x22u, 0x33u, 0x44u};
        rx_count = 0;
        check(rm_proto_rx_feed(&rx, junk, sizeof(junk)) == RM_PROTO_OK,
              "rx junk");
        check(rx_count == 0, "rx junk dropped");
        check(rx.dropped >= sizeof(junk), "rx dropped count");
    }
}

static void test_tx(void)
{
    uint8_t arena[2048];
    rm_msgpool_t pool;
    rm_mock_transport_t mock;
    rm_proto_tx_t tx;
    rm_frame_t frame;
    uint8_t wire[RM_PROTO_MAX_WIRE_LEN];
    size_t wire_len = 0u;

    check(rm_msgpool_init(&pool, arena, sizeof(arena), RM_MSG_HDR_SIZE_AM) ==
              RM_PROTO_OK,
          "tx pool init");
    rm_mock_transport_init(&mock);
    check(rm_proto_tx_init(&tx, &rm_wire_am, &pool, &mock.base) ==
              RM_PROTO_OK,
          "tx init");
    check(rm_proto_tx_submit(NULL, NULL, 0u) == RM_PROTO_ERR_INVALID,
          "tx null args rejected");

    memset(&frame, 0, sizeof(frame));
    frame.kind = RM_FRAME_KIND_A;
    frame.robot.type = 0x02u;
    frame.receiver.type = 0x12u;
    frame.receiver.id = 0x34u;
    frame.sender.type = 0x02u;
    frame.sender.id = 0x01u;
    frame.cmd = 0x0002u;
    frame.seq = 0x1500u;
    frame.payload_len = 2u;
    frame.payload[0] = 0xAAu;
    frame.payload[1] = 0xBBu;

    check(rm_proto_tx_submit(&tx, &frame, 0u) == RM_PROTO_OK, "tx submit");
    check(rm_mock_transport_pending(&mock) == 1u, "tx transport pending");
    check(rm_proto_tx_inflight(&tx) == 1u, "tx inflight");
    check(rm_proto_tx_poll(&tx, 1999u) == 0u, "tx not expired");
    check(rm_proto_tx_poll(&tx, 2001u) == 1u, "tx expired");
    check(rm_proto_tx_inflight(&tx) == 0u, "tx drained");
    check(rm_mempool_used(&pool.mem) == 0u, "tx pool freed");

    /* The timed-out frame may still report completion later; consume that
     * token so it cannot be mistaken for a newer message. */
    rm_mock_transport_complete(&mock, 1u);
    check(rm_proto_tx_poll(&tx, 2002u) == 0u, "late timeout token ignored");

    /* Transport completion reclaims before the 2 s timeout. */
    tx.orphaned = 0u; /* isolate the previous timeout case */
    frame.kind = RM_FRAME_KIND_A;
    frame.flags = 0u;
    check(rm_proto_tx_submit(&tx, &frame, 3000u) == RM_PROTO_OK,
          "tx completion submit");
    check(rm_proto_tx_inflight(&tx) == 1u, "tx completion inflight");
    rm_mock_transport_complete(&mock, 1u);
    check(rm_proto_tx_poll(&tx, 3001u) == 1u, "tx completion reaped");
    check(rm_proto_tx_inflight(&tx) == 0u, "tx completion drained");
    check(tx.completed == 1u, "tx completed counter");
    check(rm_mempool_used(&pool.mem) == 0u, "tx completion pool freed");

    /* Completion frees the oldest message, not the newest. */
    frame.seq = 0x1234u;
    check(rm_proto_tx_submit(&tx, &frame, 3002u) == RM_PROTO_OK,
          "tx fifo first");
    frame.seq = 0x5678u;
    check(rm_proto_tx_submit(&tx, &frame, 3003u) == RM_PROTO_OK,
          "tx fifo second");
    rm_mock_transport_complete(&mock, 1u);
    check(rm_proto_tx_poll(&tx, 3004u) == 1u, "tx fifo complete oldest");
    check(tx.inflight != NULL && tx.inflight->seq == 0x5678u,
          "tx fifo keeps newest");
    rm_proto_tx_release_all(&tx);
    check(rm_mempool_used(&pool.mem) == 0u, "tx fifo pool freed");
    /* Drain the released second frame's completion tag. */
    rm_mock_transport_complete(&mock, 1u);
    check(rm_proto_tx_poll(&tx, 3005u) == 0u, "stale tag ignored");

    /* A's late completion must not release still-inflight B. */
    frame.seq = 0x1111u;
    check(rm_proto_tx_submit(&tx, &frame, 4000u) == RM_PROTO_OK,
          "late A submit");
    frame.seq = 0x2222u;
    check(rm_proto_tx_submit(&tx, &frame, 5000u) == RM_PROTO_OK,
          "late B submit");
    check(rm_proto_tx_poll(&tx, 6001u) == 1u, "late A timeout");
    check(tx.inflight != NULL && tx.inflight->seq == 0x2222u,
          "late B remains after A timeout");
    rm_mock_transport_complete(&mock, 1u); /* A's late completion */
    check(rm_proto_tx_poll(&tx, 6002u) == 0u,
          "late completion does not free B");
    check(tx.inflight != NULL && tx.inflight->seq == 0x2222u,
          "late B still inflight");
    rm_mock_transport_complete(&mock, 1u); /* B completion */
    check(rm_proto_tx_poll(&tx, 6003u) == 1u, "late B completion frees B");
    check(tx.inflight == NULL, "late queue drained");
    check(rm_mempool_used(&pool.mem) == 0u, "late pool freed");

    /* Unsupported B-frame crypto mode must not become a zero-byte send. */
    {
    size_t pending_before = rm_mock_transport_pending(&mock);
    frame.kind = RM_FRAME_KIND_B;
    frame.flags = 0x01u;
    frame.len_flags = 1u;
    check(rm_frame_pack_b(&rm_wire_am, &frame, wire, sizeof(wire), &wire_len) ==
              RM_PROTO_ERR_CRYPTO_MODE,
          "unsupported mode pack rejected");
    check(rm_proto_tx_submit(&tx, &frame, 0u) == RM_PROTO_ERR_CRYPTO_MODE,
          "unsupported mode tx rejected");
    check(rm_mock_transport_pending(&mock) == pending_before,
          "no zero-byte send");
    check(rm_mempool_used(&pool.mem) == 0u, "rejected tx pool freed");
    check(rm_proto_tx_inflight(&tx) == 0u, "rejected tx not inflight");
    }

    /* Crypto disabled: an unknown mode falls back to a plaintext frame and
     * reports 0x19 instead of rejecting with 0x0D. */
    {
        size_t pending_before = rm_mock_transport_pending(&mock);
        rm_frame_crypto_set_enabled(false);
        frame.kind = RM_FRAME_KIND_B;
        frame.flags = 0x03u;
        frame.len_flags = 1u;
        frame.payload_len = 0u;
        check(rm_frame_pack_b(&rm_wire_am, &frame, wire, sizeof(wire),
                              &wire_len) == RM_PROTO_ERR_CRYPTO,
              "disabled crypto falls back");
        check(wire_len > 0u, "disabled crypto frame length");
        check((wire[rm_wire_am.b_flags_off] & 0x07u) == 0u,
              "disabled crypto clears flag bits");
        check(rm_proto_tx_submit(&tx, &frame, 0u) == RM_PROTO_OK,
              "disabled crypto submit sends");
        check(rm_mock_transport_pending(&mock) == pending_before + 1u,
              "disabled crypto frame queued");
        rm_frame_crypto_set_enabled(true);
        rm_proto_tx_release_all(&tx);
        check(rm_mempool_used(&pool.mem) == 0u, "disabled crypto pool freed");
    }
}

/* A permanently lost completion notification must not consume the tag of a
 * later message (the legacy FIFO counter could not tell them apart). */
static void test_tx_lost_completion(void)
{
    uint8_t arena[1024];
    rm_msgpool_t pool;
    rm_mock_transport_t mock;
    rm_proto_tx_t tx;
    rm_frame_t frame;

    check(rm_msgpool_init(&pool, arena, sizeof(arena), RM_MSG_HDR_SIZE_AM) ==
              RM_PROTO_OK,
          "lost pool init");
    rm_mock_transport_init(&mock);
    check(rm_proto_tx_init(&tx, &rm_wire_am, &pool, &mock.base) == RM_OK,
          "lost tx init");

    memset(&frame, 0, sizeof(frame));
    frame.kind = RM_FRAME_KIND_A;
    frame.cmd = 0x0002u;
    frame.receiver.type = 0x12u;
    frame.receiver.id = 0x34u;
    frame.payload_len = 2u;
    frame.payload[0] = 0x11u;
    frame.payload[1] = 0x22u;
    frame.seq = 0x0101u;
    check(rm_proto_tx_submit(&tx, &frame, 0u) == RM_PROTO_OK,
          "lost submit A");
    check(rm_proto_tx_poll(&tx, 2001u) == 1u, "lost A timeout");
    rm_mock_transport_lose_pending(&mock, 1u); /* A's notification is lost */

    frame.seq = 0x0202u;
    check(rm_proto_tx_submit(&tx, &frame, 3000u) == RM_PROTO_OK,
          "lost submit B");
    check(rm_proto_tx_inflight(&tx) == 1u, "lost B inflight");
    rm_mock_transport_complete(&mock, 1u);
    check(rm_proto_tx_poll(&tx, 3001u) == 1u, "lost B completion reaped");
    check(rm_proto_tx_inflight(&tx) == 0u, "lost queue drained");
    check(tx.completed == 1u, "lost completed counter");
    check(rm_mempool_used(&pool.mem) == 0u, "lost pool freed");
}

/* FI CAN splits one wire frame into 8-byte fragments; the message must stay
 * inflight until the final fragment has been completed. */
static void test_tx_fi_fragments(void)
{
    uint8_t arena[2048];
    rm_msgpool_t pool;
    rm_fi_can_transport_t can;
    rm_proto_tx_t tx;
    rm_frame_t frame;
    rm_can_frame_t frag;
    size_t frags;
    size_t i;

    check(rm_msgpool_init(&pool, arena, sizeof(arena), RM_MSG_HDR_SIZE_FI) ==
              RM_PROTO_OK,
          "frag pool init");
    rm_fi_can_transport_init(&can, &rm_wire_fi, 0x200u, 0x201u);
    check(rm_proto_tx_init(&tx, &rm_wire_fi, &pool, &can.base) == RM_OK,
          "frag tx init");

    memset(&frame, 0, sizeof(frame));
    frame.kind = RM_FRAME_KIND_A;
    frame.cmd = 0x1600u;
    frame.receiver.type = 0x01u;
    frame.receiver.id = 0x02u;
    frame.sender.type = 0x04u;
    frame.sender.id = 0x00u;
    frame.payload_len = 20u;
    for (i = 0u; i < 20u; ++i) {
        frame.payload[i] = (uint8_t)i;
    }
    check(rm_proto_tx_submit(&tx, &frame, 0u) == RM_PROTO_OK,
          "frag submit");
    frags = can.tx_count;
    check(frags > 1u, "frag split into multiple CAN frames");

    for (i = 0u; i + 1u < frags; ++i) {
        check(rm_fi_can_transport_take(&can, &frag) == RM_OK,
              "frag take");
        rm_fi_can_transport_complete(&can, 1u);
        check(rm_proto_tx_poll(&tx, 1u) == 0u,
              "frag partial does not reap");
        check(rm_proto_tx_inflight(&tx) == 1u, "frag still inflight");
    }
    check(rm_fi_can_transport_take(&can, &frag) == RM_OK, "frag last take");
    rm_fi_can_transport_complete(&can, 1u);
    check(rm_proto_tx_poll(&tx, 2u) == 1u, "frag last reaps");
    check(rm_proto_tx_inflight(&tx) == 0u, "frag queue drained");
    check(rm_mempool_used(&pool.mem) == 0u, "frag pool freed");
}

/* A permanently lost final-fragment notification for A must not prevent B's
 * tagged final fragment from reclaiming B. */
static void test_tx_fi_lost_fragment(void)
{
    uint8_t arena[2048];
    rm_msgpool_t pool;
    rm_fi_can_transport_t can;
    rm_proto_tx_t tx;
    rm_frame_t frame;
    rm_can_frame_t frag;
    size_t frags_a;
    size_t i;

    check(rm_msgpool_init(&pool, arena, sizeof(arena), RM_MSG_HDR_SIZE_FI) ==
              RM_PROTO_OK,
          "lostfrag pool init");
    rm_fi_can_transport_init(&can, &rm_wire_fi, 0x200u, 0x201u);
    check(rm_proto_tx_init(&tx, &rm_wire_fi, &pool, &can.base) == RM_OK,
          "lostfrag tx init");

    memset(&frame, 0, sizeof(frame));
    frame.kind = RM_FRAME_KIND_A;
    frame.cmd = 0x1600u;
    frame.receiver.type = 0x01u;
    frame.receiver.id = 0x02u;
    frame.sender.type = 0x04u;
    frame.payload_len = 20u;
    for (i = 0u; i < 20u; ++i) {
        frame.payload[i] = (uint8_t)(0x30u + i);
    }

    check(rm_proto_tx_submit(&tx, &frame, 0u) == RM_PROTO_OK,
          "lostfrag submit A");
    frags_a = can.tx_count;
    check(frags_a > 1u, "lostfrag A split");
    for (i = 0u; i < frags_a; ++i) {
        uint32_t tag;

        check(rm_fi_can_transport_take(&can, &frag) == RM_OK,
              "lostfrag take A");
        tag = frag.tag;
        if (i + 1u < frags_a) {
            check(rm_fi_can_transport_complete_frame(&can, tag) == RM_OK,
                  "lostfrag complete A early");
        }
        /* The final A notification is lost. */
    }
    check(rm_proto_tx_poll(&tx, 2001u) == 1u, "lostfrag A timeout");

    frame.payload[0] = 0x77u;
    check(rm_proto_tx_submit(&tx, &frame, 3000u) == RM_PROTO_OK,
          "lostfrag submit B");
    check(can.tx_count > 1u, "lostfrag B split");
    frags_a = can.tx_count;
    for (i = 0u; i < frags_a; ++i) {
        check(rm_fi_can_transport_take(&can, &frag) == RM_OK,
              "lostfrag take B");
        check(rm_fi_can_transport_complete_frame(&can, frag.tag) == RM_OK,
              "lostfrag complete B");
    }
    check(rm_proto_tx_poll(&tx, 3001u) == 1u, "lostfrag B reclaimed");
    check(rm_proto_tx_inflight(&tx) == 0u, "lostfrag queue drained");
    check(rm_mempool_used(&pool.mem) == 0u, "lostfrag pool freed");
}

/* The last fragment completing first must not release the message before the
 * earlier fragments; a duplicate old tag must not touch a new message. */
static void test_tx_fi_out_of_order(void)
{
    uint8_t arena[2048];
    rm_msgpool_t pool;
    rm_fi_can_transport_t can;
    rm_proto_tx_t tx;
    rm_frame_t frame;
    rm_can_frame_t frag[8];
    uint32_t tag[8];
    size_t frags;
    size_t i;

    check(rm_msgpool_init(&pool, arena, sizeof(arena), RM_MSG_HDR_SIZE_FI) ==
              RM_PROTO_OK,
          "ooo pool init");
    rm_fi_can_transport_init(&can, &rm_wire_fi, 0x200u, 0x201u);
    check(rm_proto_tx_init(&tx, &rm_wire_fi, &pool, &can.base) == RM_OK,
          "ooo tx init");

    memset(&frame, 0, sizeof(frame));
    frame.kind = RM_FRAME_KIND_A;
    frame.cmd = 0x1600u;
    frame.receiver.type = 0x01u;
    frame.receiver.id = 0x02u;
    frame.sender.type = 0x04u;
    frame.payload_len = 20u;
    for (i = 0u; i < 20u; ++i) {
        frame.payload[i] = (uint8_t)(0x50u + i);
    }
    check(rm_proto_tx_submit(&tx, &frame, 0u) == RM_PROTO_OK, "ooo submit");
    frags = can.tx_count;
    check(frags > 1u && frags <= 8u, "ooo fragment count");
    for (i = 0u; i < frags; ++i) {
        check(rm_fi_can_transport_take(&can, &frag[i]) == RM_OK,
              "ooo take");
        tag[i] = frag[i].tag;
    }
    check(rm_fi_can_transport_complete_frame(&can, tag[frags - 1u]) == RM_OK,
          "ooo last completes");
    check(rm_proto_tx_poll(&tx, 1u) == 0u, "ooo last alone does not reap");
    check(rm_proto_tx_inflight(&tx) == 1u, "ooo still inflight");
    for (i = 0u; i + 1u < frags; ++i) {
        check(rm_fi_can_transport_complete_frame(&can, tag[i]) == RM_OK,
              "ooo earlier completes");
    }
    check(rm_proto_tx_poll(&tx, 2u) == 1u, "ooo all fragments reap");
    check(rm_proto_tx_inflight(&tx) == 0u, "ooo drained");

    /* Duplicate completion for an already-reaped tag is ignored. */
    check(rm_fi_can_transport_complete_frame(&can, tag[0]) ==
              RM_ERR_NOT_FOUND,
          "ooo duplicate tag ignored");
    check(rm_mempool_used(&pool.mem) == 0u, "ooo pool freed");
}

/* A timed-out message's untaken fragments must leave the FI TX queue. */
static void test_tx_fi_timeout_discards_queue(void)
{
    uint8_t arena[2048];
    rm_msgpool_t pool;
    rm_fi_can_transport_t can;
    rm_proto_tx_t tx;
    rm_frame_t frame;
    rm_can_frame_t frag;

    check(rm_msgpool_init(&pool, arena, sizeof(arena), RM_MSG_HDR_SIZE_FI) ==
              RM_PROTO_OK,
          "timeout pool init");
    rm_fi_can_transport_init(&can, &rm_wire_fi, 0x200u, 0x201u);
    check(rm_proto_tx_init(&tx, &rm_wire_fi, &pool, &can.base) == RM_OK,
          "timeout tx init");
    memset(&frame, 0, sizeof(frame));
    frame.kind = RM_FRAME_KIND_A;
    frame.cmd = 0x1600u;
    frame.receiver.type = 0x01u;
    frame.receiver.id = 0x02u;
    frame.sender.type = 0x04u;
    frame.payload_len = 20u;
    check(rm_proto_tx_submit(&tx, &frame, 0u) == RM_PROTO_OK,
          "timeout submit");
    check(rm_fi_can_transport_take(&can, &frag) == RM_OK, "timeout take one");
    check(rm_proto_tx_poll(&tx, 2001u) == 1u, "timeout message reaped");
    check(rm_fi_can_transport_take(&can, &frag) == RM_ERR_NOT_FOUND,
          "timeout drops untaken fragments");
    check(rm_mempool_used(&pool.mem) == 0u, "timeout pool freed");
}

static void test_ctx(void)
{
    uint8_t arena[1024];
    rm_msgpool_t pool;
    rm_mock_transport_t mock;
    rm_proto_rx_t rx;
    rm_proto_ctx_t ctx;
    rm_local_addr_t local;
    rm_cmd_entry_t table[1];
    rm_frame_t frame;
    int handler_calls_backup;

    check(rm_msgpool_init(&pool, arena, sizeof(arena), RM_MSG_HDR_SIZE_AM) ==
              RM_PROTO_OK,
          "ctx pool init");
    rm_mock_transport_init(&mock);
    check(rm_proto_rx_init(&rx, &rm_wire_am, rx_cb, NULL) == RM_PROTO_OK,
          "ctx rx init");

    local.type = 0x12u;
    local.id = 0x34u;
    table[0].cmd_id = 0x0002u;
    table[0].min_len = 0u;
    table[0].max_len = 0x200u;
    table[0].handler = test_handler;
    table[0].flags = 0u;

    check(rm_proto_ctx_init(&ctx, &rm_wire_am, &local, &pool, &rx,
                            &mock.base, table, 1u) == RM_PROTO_OK,
          "ctx init");

    memset(&frame, 0, sizeof(frame));
    frame.kind = RM_FRAME_KIND_A;
    frame.cmd = 0x0002u;
    frame.receiver.type = 0x12u;
    frame.receiver.id = 0x34u;
    frame.payload_len = 2u;
    handler_calls_backup = handler_calls;
    check(rm_proto_ctx_handle(&ctx, &frame, &ctx) == RM_PROTO_OK,
          "ctx handle");
    check(handler_calls == handler_calls_backup + 1, "ctx handler called");

    frame.receiver.type = 0x99u;
    frame.receiver.id = 0x99u;
    check(rm_proto_ctx_handle(&ctx, &frame, &ctx) ==
              RM_PROTO_ERR_ADDR_FILTER,
          "ctx filter reject");
}

int main(void)
{
    test_a5();
    test_rx_stream();
    test_tx();
    test_tx_lost_completion();
    test_tx_fi_fragments();
    test_tx_fi_lost_fragment();
    test_tx_fi_out_of_order();
    test_tx_fi_timeout_discards_queue();
    test_ctx();

    printf("proto extra: %s (%d failures)\n", failures == 0 ? "PASS" : "FAIL",
           failures);
    return failures == 0 ? 0 : 1;
}
