#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fi/fi_app.h"
#include "mock_fi_hal.h"
#include "rm/core/endian.h"
#include "rm/crypto/crc.h"
#include "rm/proto/frame.h"
#include "rm/proto/wire.h"
#include "rm/types.h"

static int failures;
static int sends;
static uint8_t last_flags;

static int check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        failures++;
        return 0;
    }
    return 1;
}

static rm_err_t send_cb(void *ctx, uint16_t cmd, uint8_t flags,
                        const uint8_t *payload, size_t len)
{
    (void)ctx;
    (void)cmd;
    (void)payload;
    (void)len;
    last_flags = flags;
    sends++;
    return RM_OK;
}

static unsigned acks;
static uint16_t ack_seq;

static rm_err_t capture_ack(void *ctx, const rm_frame_t *request)
{
    uint8_t wire[RM_FRAME_ACK_WIRE_LEN];
    size_t consumed = 0u;
    rm_frame_t ack;
    const rm_addr_t robot = {2u, 7u};
    const rm_addr_t sender = {4u, 0u};

    (void)ctx;
    size_t len = rm_frame_pack_ack(&rm_wire_fi, request, robot, sender, wire);
    if (!check(rm_frame_parse(&rm_wire_fi, wire, len, &ack, &consumed) ==
                   RM_PROTO_OK && ack.flags == RM_FRAME_ACK_RESP &&
                   ack.cmd == request->wire_cmd && ack.payload_len == 2u,
               "FI ACK wire contents")) {
        return RM_ERR_IO;
    }
    ack_seq = rm_get_le16(ack.payload);
    ++acks;
    return RM_OK;
}

static rm_err_t receive_mc_frame(fi_app_t *app, const rm_frame_t *frame)
{
    uint8_t wire[RM_PROTO_MAX_WIRE_LEN];
    size_t len = 0u;
    size_t offset;

    if (rm_frame_pack_b(&rm_wire_fi, frame, wire, sizeof(wire), &len) !=
        RM_PROTO_OK) {
        return RM_ERR_IO;
    }
    for (offset = 0u; offset < len; offset += 8u) {
        size_t remaining = len - offset;
        uint8_t chunk = (uint8_t)((remaining > 8u) ? 8u : remaining);
        rm_err_t rc = fi_app_handle_can(app, 0xFEu, &wire[offset], chunk);

        if (rc != RM_OK) {
            return rc;
        }
    }
    return RM_OK;
}

/* Small two-card RFID front end: read streams return the addressed record,
 * write streams update one half of the record selected by its UID bytes. */
typedef struct fake_tag {
    uint8_t uid[2][FI_RFID_UID_LEN];  /* immutable physical card UID */
    uint8_t card[2][FI_RFID_UID_LEN]; /* programmable record */
    uint8_t burst[FI_RFID_RESPONSE_MAX];
    size_t burst_len;
    uint8_t count;
} fake_tag_t;

static unsigned fake_find(fake_tag_t *t, const uint8_t uid[FI_RFID_UID_LEN])
{
    unsigned i;

    for (i = 0u; i < 2u; ++i) {
        if (memcmp(t->uid[i], uid, FI_RFID_UID_LEN) == 0) {
            return i;
        }
    }
    return 2u;
}

static rm_err_t tag_reset(void *ctx)
{
    (void)ctx;
    return RM_OK;
}

static rm_err_t tag_read_reg(void *ctx, uint8_t reg, uint8_t *value)
{
    fake_tag_t *t = (fake_tag_t *)ctx;

    *value = (reg == 0x1Cu) ? t->count : 0u;
    return RM_OK;
}

static rm_err_t tag_write_reg(void *ctx, uint8_t reg, uint8_t value)
{
    (void)ctx;
    (void)reg;
    (void)value;
    return RM_OK;
}

static rm_err_t tag_burst_read(void *ctx, uint8_t reg, uint8_t *dst,
                               size_t len)
{
    fake_tag_t *t = (fake_tag_t *)ctx;

    (void)reg;
    memset(dst, 0, len);
    if (len > t->burst_len) {
        len = t->burst_len;
    }
    memcpy(dst, t->burst, len);
    return RM_OK;
}

static rm_err_t tag_command(void *ctx, uint8_t cmd)
{
    (void)ctx;
    (void)cmd;
    return RM_OK;
}

static rm_err_t tag_send_stream(void *ctx, const uint8_t *buf, size_t len)
{
    fake_tag_t *t = (fake_tag_t *)ctx;

    if ((len >= 20u) && (buf[6] == 0x21u)) {
        unsigned slot = fake_find(t, &buf[7]);

        if (slot < 2u) {
            unsigned half = (buf[15] != 0u) ? 1u : 0u;

            memcpy(&t->card[slot][half * 4u], &buf[16], 4u);
        }
        t->burst[0] = 0u;
        t->burst_len = 1u;
        t->count = 1u;
        return RM_OK;
    }
    if ((len >= 17u) && (buf[6] == 0x23u)) {
        unsigned slot = fake_find(t, &buf[7]);

        if (slot < 2u) {
            t->burst[0] = 0u; /* front-end status/length byte */
            memcpy(&t->burst[1], t->card[slot], FI_RFID_UID_LEN);
            t->burst_len = FI_RFID_UID_LEN + 1u;
            t->count = FI_RFID_UID_LEN + 1u;
        }
        return RM_OK;
    }
    return RM_OK;
}

static rm_err_t tag_wait_status(void *ctx, uint32_t timeout_ms,
                                uint8_t *status)
{
    (void)ctx;
    (void)timeout_ms;
    *status = FI_RFID_STATUS_DONE | FI_RFID_STATUS_RESPONSE;
    return RM_OK;
}

static const fi_rfid_chip_ops_t k_tag_ops = {
    .ctx = NULL,
    .reset = tag_reset,
    .read_reg = tag_read_reg,
    .write_reg = tag_write_reg,
    .burst_read = tag_burst_read,
    .command = tag_command,
    .send_stream = tag_send_stream,
    .wait_status = tag_wait_status,
};

static void test_two_card_records(void)
{
    mock_fi_hal_t mock;
    fi_app_t app;
    fake_tag_t tag;
    fi_rfid_chip_ops_t tag_ops;
    uint8_t target[FI_RFID_UID_LEN];

    memset(&tag, 0, sizeof(tag));
    for (unsigned i = 0u; i < FI_RFID_UID_LEN; ++i) {
        tag.card[0][i] = (uint8_t)(0x10u + i);
        tag.card[1][i] = (uint8_t)(0x40u + i);
    }
    rm_crc16_append(tag.card[0], FI_RFID_UID_LEN);
    rm_crc16_append(tag.card[1], FI_RFID_UID_LEN);
    memcpy(tag.uid[0], tag.card[0], FI_RFID_UID_LEN);
    memcpy(tag.uid[1], tag.card[1], FI_RFID_UID_LEN);

    mock_fi_hal_init(&mock);
    fi_app_init(&app, mock_fi_hal_ops(&mock));
    fi_app_set_send(&app, send_cb, NULL);
    (void)fi_app_start(&app);

    tag_ops = k_tag_ops;
    tag_ops.ctx = &tag;
    app.rfid.ops = &tag_ops;
    app.rfid.ready = true;
    app.rfid.uid_count = 2u;
    memcpy(app.rfid.uid_table[0], tag.card[0], FI_RFID_UID_LEN);
    memcpy(app.rfid.uid_table[1], tag.card[1], FI_RFID_UID_LEN);
    fi_uid_queue_init(&app.uidq);

    /* Read mode queues both cards' records. */
    fi_app_card_tick(&app);
    check(fi_uid_queue_count(&app.uidq) == 2u, "two cards reported");

    /* A write target equal to card 0 only programs card 1. */
    memcpy(target, tag.card[0], FI_RFID_UID_LEN);
    memcpy(app.commands.write_uid, target, FI_RFID_UID_LEN);
    app.commands.write_pending = true;
    fi_app_card_tick(&app);
    check(app.write_status == RM_OK, "two-card write status");
    check(memcmp(tag.card[0], target, FI_RFID_UID_LEN) == 0,
          "matching card left unchanged");
    check(memcmp(tag.card[1], target, FI_RFID_UID_LEN) == 0,
          "non-matching card programmed");
}

int main(void)
{
    mock_fi_hal_t mock;

    test_two_card_records();
    fi_app_t app;
    fi_cmd_frame_t frame;

    mock_fi_hal_init(&mock);
    fi_app_init(&app, mock_fi_hal_ops(&mock));
    fi_app_set_send(&app, send_cb, NULL);
    /* The mock chip never reports ready; startup must surface that failure
     * while still initialising the rest of the application. */
    check(fi_app_start(&app) == RM_ERR_TIMEOUT, "fi_app_start rfid timeout");
    check(app.initialized, "fi_app initialized");
    check(!app.rfid_ready, "fi_app rfid not ready");

    check(fi_app_poll(&app, 0u) == RM_OK, "fi_app poll start");
    check(fi_app_poll(&app, 10u) == RM_OK, "fi_app poll 10ms");
    check(fi_app_poll(&app, 100u) == RM_OK, "fi_app poll 100ms");
    check(fi_app_poll(&app, 500u) == RM_OK, "fi_app poll 500ms");

    /* 0x1600 flags come from the runtime request descriptor (initial 2). */
    {
        uint8_t uid[FI_UID_LEN] = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u};

        check(fi_uid_queue_add(&app.uidq, uid) == FI_UID_ADDED,
              "fi_app flag uid add");
        check(fi_app_poll(&app, 600u) == RM_OK, "fi_app flag poll");
        check(last_flags == 2u, "0x1600 initial runtime flags");
        app.desc.request[3] = 1u;
        check(fi_uid_queue_add(&app.uidq, uid) == FI_UID_ADDED,
              "fi_app flag uid add 2");
        check(fi_app_poll(&app, 700u) == RM_OK, "fi_app flag poll 2");
        check(last_flags == 1u, "0x1600 follows runtime request flags");
    }

    memset(&frame, 0, sizeof(frame));
    frame.cmd = FI_CMD_DEVICE_INFO;
    frame.receiver_type = 0xFFu;
    frame.receiver_id = 0xFFu;
    check(fi_app_handle_frame(&app, &frame) == RM_OK, "fi_app 0x80");
    check(sends > 0, "fi_app reply sent");

    /* CAN path: pack a B frame, split into <=8-byte CAN payloads, reassemble. */
    {
        rm_frame_t wire_frame;
        uint8_t wire[RM_PROTO_MAX_WIRE_LEN];
        size_t wire_len = 0u;
        size_t off;
        int before = sends;
        memset(&wire_frame, 0, sizeof(wire_frame));
        wire_frame.kind = RM_FRAME_KIND_B;
        wire_frame.robot.type = 2u;
        wire_frame.receiver.type = 0xFFu;
        wire_frame.receiver.id = 0xFFu;
        wire_frame.sender.type = 1u;
        wire_frame.cmd = FI_CMD_DEVICE_INFO;
        wire_frame.payload_len = 0u;
        check(rm_frame_pack_b(&rm_wire_fi, &wire_frame, wire, sizeof(wire),
                              &wire_len) == RM_PROTO_OK,
              "fi_app pack B");
        for (off = 0u; off < wire_len; off += 8u) {
            size_t chunk = wire_len - off;
            if (chunk > 8u) {
                chunk = 8u;
            }
            check(fi_app_handle_can(&app, 0x123u, &wire[off],
                                    (uint8_t)chunk) == RM_OK,
                  "fi_app can chunk");
        }
        check(sends > before, "fi_app can dispatch");
    }

    /* Two CAN sources interleaved must not corrupt each other's stream. */
    {
        rm_frame_t f1;
        rm_frame_t f2;
        uint8_t w1[RM_PROTO_MAX_WIRE_LEN];
        uint8_t w2[RM_PROTO_MAX_WIRE_LEN];
        size_t l1 = 0u;
        size_t l2 = 0u;
        size_t off;
        int before = sends;

        memset(&f1, 0, sizeof(f1));
        f1.kind = RM_FRAME_KIND_B;
        f1.robot.type = 2u;
        f1.receiver.type = 0xFFu;
        f1.receiver.id = 0xFFu;
        f1.sender.type = 2u;
        f1.sender.id = 1u;
        f1.cmd = FI_CMD_DEVICE_INFO;
        f2 = f1;
        f2.sender.id = 2u;
        check(rm_frame_pack_b(&rm_wire_fi, &f1, w1, sizeof(w1), &l1) ==
                  RM_PROTO_OK,
              "fi_app source1 pack");
        check(rm_frame_pack_b(&rm_wire_fi, &f2, w2, sizeof(w2), &l2) ==
                  RM_PROTO_OK,
              "fi_app source2 pack");
        for (off = 0u; (off < l1) || (off < l2); off += 8u) {
            if (off < l1) {
                size_t n = l1 - off;
                if (n > 8u) {
                    n = 8u;
                }
                check(fi_app_handle_can(&app, 0x123u, &w1[off], (uint8_t)n) ==
                          RM_OK,
                      "fi_app source1 feed");
            }
            if (off < l2) {
                size_t n = l2 - off;
                if (n > 8u) {
                    n = 8u;
                }
                check(fi_app_handle_can(&app, 0x124u, &w2[off], (uint8_t)n) ==
                          RM_OK,
                      "fi_app source2 feed");
            }
        }
        check(sends == before + 2, "fi_app two sources replied");

        /* A query addressed to another module must produce no reply. */
        f1.receiver.type = 4u;
        f1.receiver.id = 1u;
        check(rm_frame_pack_b(&rm_wire_fi, &f1, w1, sizeof(w1), &l1) ==
                  RM_PROTO_OK,
              "fi_app foreign pack");
        for (off = 0u; off < l1; off += 8u) {
            size_t n = l1 - off;
            if (n > 8u) {
                n = 8u;
            }
            check(fi_app_handle_can(&app, 0x123u, &w1[off], (uint8_t)n) ==
                      RM_OK,
                  "fi_app foreign feed");
        }
        check(sends == before + 2, "fi_app foreign address ignored");
    }

    /* Two stalled partial streams must be reclaimed after the timeout so a
     * new source can still reach the command handler. */
    {
        static const uint8_t partial[3] = {0x5Au, 0x00u, 0x00u};
        rm_frame_t f3;
        uint8_t w3[RM_PROTO_MAX_WIRE_LEN];
        size_t l3 = 0u;
        size_t off3;
        int before3 = sends;

        check(fi_app_handle_can(&app, 0x200u, partial, 3u) == RM_OK,
              "fi_app stale slot 1");
        check(fi_app_handle_can(&app, 0x201u, partial, 3u) == RM_OK,
              "fi_app stale slot 2");
        memset(&f3, 0, sizeof(f3));
        f3.kind = RM_FRAME_KIND_B;
        f3.robot.type = 2u;
        f3.receiver.type = 0xFFu;
        f3.receiver.id = 0xFFu;
        f3.sender.type = 2u;
        f3.sender.id = 3u;
        f3.cmd = FI_CMD_DEVICE_INFO;
        check(rm_frame_pack_b(&rm_wire_fi, &f3, w3, sizeof(w3), &l3) ==
                  RM_PROTO_OK,
              "fi_app stale source pack");
        check(fi_app_handle_can(&app, 0x202u, w3, 8u) == RM_ERR_NOMEM,
              "fi_app fresh slots busy");
        check(sends == before3, "fi_app no reply while slots busy");
        mock_fi_hal_advance(&mock, FI_APP_CAN_SOURCE_TIMEOUT_MS + 10u);
        for (off3 = 0u; off3 < l3; off3 += 8u) {
            size_t n = l3 - off3;

            if (n > 8u) {
                n = 8u;
            }
            check(fi_app_handle_can(&app, 0x202u, &w3[off3],
                                    (uint8_t)n) == RM_OK,
                  "fi_app stale source feed");
        }
        check(sends == before3 + 1, "fi_app stale slot recycled");
    }

    /* 0x85 reaches the platform reset entry from the application poll. */
    frame.cmd = FI_CMD_RESET;
    frame.payload_len = 0u;
    check(fi_app_handle_frame(&app, &frame) == RM_OK, "fi_app 0x85");
    check(mock.reset_count == 0u, "fi_app reset deferred");
    (void)fi_app_poll(&app, 1100u);
    check(mock.reset_count == 1u, "fi_app reset reaches platform");

    /* 0x1605 selects a persistent program mode: with no card present the
     * status is observable, the mode stays active, and 0x1606 clears it. */
    {
        rm_frame_t mc = {
            .len_flags = 1u, .cmd = FI_CMD_WRITE_UID, .seq = 42u,
            .sender = {1u, 0u}, .receiver = {4u, 0xFFu},
            .flags = RM_FRAME_ACK_REQ, .payload_len = FI_RFID_UID_LEN
        };
        uint8_t selection[5];

        app.send_ack = capture_ack;
        check(receive_mc_frame(&app, &mc) == RM_OK,
              "fragmented MC 0x1605 accepted");
        check(acks == 1u && ack_seq == mc.seq, "FI acknowledges MC request");
        memcpy(selection, app.desc.request, sizeof(selection));
        (void)fi_app_poll(&app, 1000u);
        check(app.commands.write_pending, "no-card write mode persists");
        check(app.write_status == RM_ERR_NOT_FOUND,
              "no-card write status observable");

        mc.cmd = FI_CMD_WRITE_MODE;
        mc.payload_len = 0u;
        mc.flags = 0u;
        check(receive_mc_frame(&app, &mc) == RM_OK,
              "fragmented empty MC 0x1606 accepted");
        check(!app.commands.write_pending, "0x1606 clears write mode");
        check(app.commands.read_pending, "0x1606 sets read marker");
        check(memcmp(selection, app.desc.request, sizeof(selection)) == 0,
              "empty 0x1606 preserves read selections and destination");
    }

    printf("fi_app: %s (sends=%d)\n", failures == 0 ? "PASS" : "FAIL", sends);
    return failures == 0 ? 0 : 1;
}
