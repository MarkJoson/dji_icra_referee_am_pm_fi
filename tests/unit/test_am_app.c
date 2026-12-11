#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "am/am_app.h"
#include "mock_am_hal.h"
#include "rm/core/endian.h"
#include "rm/proto/frame.h"
#include "rm/proto/wire.h"
#include "rm/types.h"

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

static void test_mc_request(am_app_t *app)
{
    uint8_t wire[RM_PROTO_MAX_WIRE_LEN];
    size_t len = 0u;
    size_t consumed = 0u;
    rm_frame_t request = {
        .kind = RM_FRAME_KIND_A, .cmd = 0x1500u, .sender = {1u, 0u},
        .receiver = {0xFFu, 0xFFu}, .robot = {3u, 7u}, .payload_len = 1u
    };
    rm_frame_t reply;

    check(rm_frame_pack_a(&rm_wire_am, &request, wire, sizeof(wire), &len) ==
              RM_PROTO_OK, "MC heartbeat packs");
    check(am_app_feed(app, wire, len) == RM_OK, "MC heartbeat accepted");
    check(app->params.record.robot_type == 3u && app->params.record.robot_id == 7u,
          "MC heartbeat identity learned from header");

    request.kind = RM_FRAME_KIND_B;
    request.len_flags = 1u;
    request.cmd = 0x1018u;
    request.receiver = (rm_addr_t){2u, 0xFFu};
    request.seq = 0x4321u;
    request.flags = RM_FRAME_ACK_REQ | 2u;
    check(rm_frame_pack_b(&rm_wire_am, &request, wire, sizeof(wire), &len) ==
              RM_PROTO_OK, "encrypted MC config query packs");
    uint16_t wire_cmd = rm_get_le16(&wire[rm_wire_am.b_cmd_off]);
    check(am_app_feed(app, wire, len) == RM_OK,
          "MC one-byte config query accepted");
    len = rm_transport_read(&app->transport.base, wire, sizeof(wire));
    check(rm_frame_parse(&rm_wire_am, wire, len, &reply, &consumed) ==
              RM_PROTO_OK && reply.flags == RM_FRAME_ACK_RESP &&
              reply.cmd == wire_cmd && reply.payload_len == 2u &&
              rm_get_le16(reply.payload) == request.seq,
          "AM acknowledges encrypted request with its wire command and sequence");
    len = rm_transport_read(&app->transport.base, wire, sizeof(wire));
    check(rm_frame_parse(&rm_wire_am, wire, len, &reply, &consumed) ==
              RM_PROTO_OK && reply.cmd == 0x1018u && reply.payload_len == 12u &&
              reply.kind == RM_FRAME_KIND_B && reply.flags == 0u &&
              reply.robot.type == 3u && reply.robot.id == 7u,
          "AM returns config using the learned robot identity");

    static const struct {
        uint16_t cmd;
        uint16_t request_len;
        uint16_t reply_len;
    } cases[] = {
        {0x1017u, 12u, 12u}, {0x1018u, 0u, 12u}, {0x101Bu, 0u, 48u},
        {0x1010u, 0u, 12u}, {0x1009u, 0u, 17u}, {0x1013u, 0u, 16u},
        {0x0100u, 0u, 0u}
    };
    check(am_params_save(&app->params) == RM_OK, "persist AM config for query");
    request.sender = (rm_addr_t){0x81u, 0x43u};
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        request.cmd = cases[i].cmd;
        request.payload_len = cases[i].request_len;
        memcpy(request.payload, app->params.record.beat_bias, 12u);
        for (unsigned version = 0u; version < 2u; ++version) {
            request.kind = (rm_frame_kind_t)version;
            request.flags = 0u;
            if (request.kind == RM_FRAME_KIND_A) {
                check(rm_frame_pack_a(&rm_wire_am, &request, wire, sizeof(wire),
                                      &len) == RM_PROTO_OK, "pack AM A request");
            } else {
                if (request.cmd == 0x1017u) {
                    request.flags = RM_FRAME_ACK_REQ;
                }
                check(rm_frame_pack_b(&rm_wire_am, &request, wire, sizeof(wire),
                                      &len) == RM_PROTO_OK, "pack AM B request");
            }
            check(am_app_feed(app, wire, len) == RM_OK, "dispatch AM request");
            if (request.flags != 0u) {
                len = rm_transport_read(&app->transport.base, wire, sizeof(wire));
                check(rm_frame_parse(&rm_wire_am, wire, len, &reply, &consumed) ==
                          RM_PROTO_OK && reply.kind == RM_FRAME_KIND_B &&
                          reply.flags == RM_FRAME_ACK_RESP &&
                          reply.cmd == request.cmd && reply.seq == request.seq &&
                          reply.payload_len == 2u &&
                          rm_get_le16(reply.payload) == request.seq,
                      "AM threshold transport ACK");
            }
            len = rm_transport_read(&app->transport.base, wire, sizeof(wire));
            check(rm_frame_parse(&rm_wire_am, wire, len, &reply, &consumed) ==
                      RM_PROTO_OK && consumed == len && reply.kind == request.kind &&
                      reply.flags == 0u && reply.cmd == request.cmd &&
                      reply.receiver.type == request.sender.type &&
                      reply.receiver.id == request.sender.id &&
                      reply.payload_len == cases[i].reply_len,
                  "AM business reply follows request version and full address");
        }
    }
}

static unsigned take_reports(am_app_t *app, uint16_t cmd, rm_frame_t *out)
{
    unsigned count = 0;
    uint8_t wire[RM_PROTO_MAX_WIRE_LEN];
    size_t n;
    while ((n = rm_transport_read(&app->transport.base, wire, sizeof(wire))) != 0) {
        rm_frame_t frame;
        size_t used;
        if (rm_frame_parse(&rm_wire_am,wire,n,&frame,&used) == RM_PROTO_OK && frame.cmd == cmd) {
            *out = frame;
            ++count;
        }
    }
    return count;
}

static void test_periodic_and_stats(void)
{
    mock_am_hal_t mock;
    am_app_t app;
    rm_frame_t req = {.receiver = {2,0xff}, .sender = {0x81,0x43}, .cmd = 0x1012};
    rm_frame_t out;
    uint8_t wire[RM_PROTO_MAX_WIRE_LEN];
    size_t n;
    mock_am_hal_init(&mock);
    am_app_init(&app,mock_am_hal_ops(&mock));
    check(am_app_start(&app) == RM_OK, "start periodic fixture");
    check(rm_frame_pack_a(&rm_wire_am,&req,wire,sizeof(wire),&n) == RM_PROTO_OK &&
          am_app_feed(&app,wire,n) == RM_OK && take_reports(&app,0x1012,&out) == 1 &&
          out.receiver.type == 1 && out.receiver.id == 0, "ADC report always goes to MC");
    for (unsigned tick = 1; tick <= 3; ++tick) {
        mock.now_ms = tick * 500u;
        (void)am_app_poll(&app,mock.now_ms);
        unsigned count = take_reports(&app,0x1019,&out);
        check(count == (tick == 3 ? 1u : 0u), "strict periodic time boundary");
        if (count != 0) check(out.kind == RM_FRAME_KIND_B, "periodic B report");
    }
    req.cmd = 0x1017;
    req.payload_len = 12;
    memcpy(req.payload, app.params.record.beat_bias, 12);
    check(rm_frame_pack_a(&rm_wire_am,&req,wire,sizeof(wire),&n) == RM_PROTO_OK &&
          am_app_feed(&app,wire,n) == RM_OK && app.commands.threshold_received,
          "accepted configuration suppresses periodic report");
    req.cmd = 0x2f;
    req.payload_len = 0;
    check(rm_frame_pack_a(&rm_wire_am,&req,wire,sizeof(wire),&n) == RM_PROTO_OK &&
          am_app_feed(&app,wire,n) == RM_OK && take_reports(&app,0x2f,&out) == 1 &&
          out.flags == RM_FRAME_ACK_REQ && out.payload_len == 256, "AM reliable stats reply");
    uint16_t seq = out.seq;
    for (unsigned tick = 1; tick <= 10; ++tick) {
        mock.now_ms += 500;
        (void)am_app_poll(&app,mock.now_ms);
        unsigned count = take_reports(&app,0x2f,&out);
        check(count == (tick < 10 ? 1u : 0u) && out.seq == seq, "ten attempts on one sequence");
    }
}

static void test_event_descriptor(void)
{
    mock_am_hal_t mock;
    am_app_t app;
    rm_frame_t req = {.receiver = {2,0xff}, .sender = {1,0}, .cmd = 0x1015,
                      .payload = {0x81}, .payload_len = 1};
    uint8_t wire[RM_PROTO_MAX_WIRE_LEN], saved[RM_PROTO_MAX_WIRE_LEN];
    size_t len = 0, used = 0;
    rm_frame_t out;
    mock_am_hal_init(&mock);
    am_app_init(&app, mock_am_hal_ops(&mock));
    check(am_app_start(&app) == RM_OK, "start descriptor fixture");
    while (rm_transport_read(&app.transport.base, wire, sizeof(wire)) != 0u) {}
    check(rm_frame_pack_a(&rm_wire_am, &req, wire, sizeof(wire), &len) == RM_PROTO_OK &&
          am_app_feed(&app, wire, len) == RM_OK, "configure 0x1000 destination");
    check(rm_transport_read(&app.transport.base, wire, sizeof(wire)) == 0u,
          "0x1015 has no business response");
    uint8_t event[] = {0, 2};
    app.attack.event_cb(app.attack.event_user, AM_CAN_ID_ATTACK, event, sizeof(event));
    len = rm_transport_read(&app.transport.base, saved, sizeof(saved));
    check(rm_frame_parse(&rm_wire_am, saved, len, &out, &used) == RM_PROTO_OK &&
          out.cmd == 0x1000 && out.receiver.type == 0x81 && out.receiver.id == 0 &&
          out.payload_len == 12 && out.flags == (RM_FRAME_ACK_REQ | 2u),
          "event consumes configured destination and mode");
    mock_am_hal_advance(&mock, 500);
    (void)am_app_poll(&app, mock.now_ms);
    size_t n = rm_transport_read(&app.transport.base, wire, sizeof(wire));
    check(n == len && memcmp(saved, wire, len) == 0, "event retry is byte identical");
}

int main(void)
{
    test_event_descriptor();
    test_periodic_and_stats();
    mock_am_hal_t mock;
    am_app_t app;
    rm_frame_t frame;
    uint8_t wire[RM_PROTO_MAX_WIRE_LEN];
    size_t wire_len = 0u;
    uint16_t adc[AM_ATTACK_CHANNELS * AM_ATTACK_SAMPLES];
    size_t i;

    mock_am_hal_init(&mock);
    am_app_init(&app, mock_am_hal_ops(&mock));
    check(am_app_start(&app) == RM_OK, "am_app_start");
    check(app.initialized, "am_app initialized");

    /* Startup self-test and reference raw UID report. */
    check(mock.option_repaired, "boot meta repaired");
    check(app.selftest.boot_checked && app.selftest.boot_ok,
          "boot self-test ran");
    /* 0x151 state 0 at calibration start; the raw UID report is gated by a
     * 0x240+group hit event and repeats on a ~500 ms poll cadence. */
    check(mock_am_hal_can_count(&mock) == 1u, "startup 0x151 state 0");
    if (mock_am_hal_can_count(&mock) >= 1u) {
        const mock_am_can_msg_t *s0 = mock_am_hal_can_at(&mock, 0);

        check((s0 != NULL) && (s0->id == AM_CAN_ID_STARTUP) &&
                  (s0->len == 1u) && (s0->data[0] == 0u),
              "startup 0x151 state 0 frame");
    }
    /* taskinit queues three empty 0x1102 indications before the protocol
     * task starts; drain them so later frame reads see only new traffic. */
    {
        uint8_t ev[RM_PROTO_MAX_WIRE_LEN];
        size_t k;

        for (k = 0u; k < 3u; ++k) {
            rm_frame_t evf;
            size_t used = 0u;
            size_t n = rm_transport_read(&app.transport.base, ev, sizeof(ev));

            check((n > 0u) &&
                      (rm_frame_unpack_a(&rm_wire_am, ev, n, &evf, &used) ==
                       RM_PROTO_OK) &&
                      (evf.cmd == AM_CAN_ID_LED_ERROR),
                  "startup 0x1102 indication");
        }
        check(rm_mock_transport_pending(&app.transport) == 0u,
              "startup indications drained");
    }

    am_app_note_uid_gate(&app);
    check(am_app_poll(&app, 500u) == RM_OK, "UID gate poll");
    {
        uint32_t uid_id = (((uint32_t)AM_CAN_ID_UID_BASE +
                            (uint32_t)app.params.record.group) &
                           0x7FFu) << 18;
        const mock_am_can_msg_t *m8 = NULL;
        const mock_am_can_msg_t *m5 = NULL;
        size_t ci;

        for (ci = 0u; ci < mock_am_hal_can_count(&mock); ++ci) {
            const mock_am_can_msg_t *msg = mock_am_hal_can_at(&mock, ci);

            if ((msg != NULL) && (msg->id == uid_id) && (msg->len == 8u)) {
                m8 = msg;
            }
            if ((msg != NULL) && (msg->id == (uid_id | 1u)) &&
                (msg->len == 5u)) {
                m5 = msg;
            }
        }
        check((m8 != NULL) && (m5 != NULL), "UID 8+5 split");
        check((m8 != NULL) &&
                  (memcmp(m8->data, app.device_uid, 8u) == 0),
              "UID first fragment");
    }
    /* The 500 ms poll also queues the periodic one-byte 0x1500 status. */
    {
        uint8_t ev[RM_PROTO_MAX_WIRE_LEN];
        rm_frame_t evf;
        size_t used = 0u;
        size_t n = rm_transport_read(&app.transport.base, ev, sizeof(ev));

        check((n > 0u) &&
                  (rm_frame_unpack_a(&rm_wire_am, ev, n, &evf, &used) ==
                   RM_PROTO_OK) &&
                  (evf.cmd == 0x1500u) && (evf.payload_len == 1u) &&
                  (evf.receiver.type == 1u) && (evf.receiver.id == 0u) &&
                  (evf.payload[0] == 0u),
              "periodic 0x1500 status");
        while (rm_mock_transport_pending(&app.transport) != 0u) {
            (void)rm_transport_read(&app.transport.base, ev, sizeof(ev));
        }
        /* The next 500 ms period produces a second status frame. */
        check(am_app_poll(&app, 1000u) == RM_OK, "second status poll");
        n = rm_transport_read(&app.transport.base, ev, sizeof(ev));
        check((n > 0u) &&
                  (rm_frame_unpack_a(&rm_wire_am, ev, n, &evf, &used) ==
                   RM_PROTO_OK) &&
                  (evf.cmd == 0x1500u) && (evf.payload_len == 1u),
              "second periodic 0x1500 status");
        while (rm_mock_transport_pending(&app.transport) != 0u) {
            (void)rm_transport_read(&app.transport.base, ev, sizeof(ev));
        }
    }

    memset(&frame, 0, sizeof(frame));
    frame.kind = RM_FRAME_KIND_A;
    frame.robot.type = 0x02u;
    frame.receiver.type = 0xFFu;
    frame.receiver.id = 0xFFu;
    frame.sender.type = 0x02u;
    frame.sender.id = 0x07u;
    frame.seq = 0x1234u;
    frame.cmd = 0x0080u;
    frame.payload_len = 0u;
    check(rm_frame_pack_a(&rm_wire_am, &frame, wire, sizeof(wire), &wire_len) ==
              RM_PROTO_OK,
          "am frame pack");
    check(am_app_feed(&app, wire, wire_len) == RM_OK, "am_app feed");
    check(rm_mock_transport_pending(&app.transport) > 0u,
          "am_app reply pending");

    /* The reply goes to the request sender and carries a non-zero sequence. */
    {
        uint8_t out[RM_PROTO_MAX_WIRE_LEN];
        rm_frame_t reply;
        size_t consumed = 0u;
        size_t n = rm_transport_read(&app.transport.base, out, sizeof(out));

        check(n > 0u, "am reply read");
        check(rm_frame_unpack_a(&rm_wire_am, out, n, &reply, &consumed) ==
                  RM_PROTO_OK,
              "am reply unpack");
        check(reply.receiver.type == 0x02u && reply.receiver.id == 0x07u,
              "am reply addressed to sender");
        check(reply.seq != 0u, "am reply sequence advanced");
    }

    /* Dispatch-level "no handler" (line 0x10) and AM business I/O errors
     * (also line 0x10) must stay distinguishable, as must table-level length
     * rejection and parameter errors. */
    {
        rm_frame_t bad;
        uint8_t group;

        bad = frame;
        bad.cmd = 0x7777u;
        bad.payload_len = 0u;
        check(rm_frame_pack_a(&rm_wire_am, &bad, wire, sizeof(wire),
                              &wire_len) == RM_PROTO_OK,
              "am unknown command pack");
        check(am_app_feed(&app, wire, wire_len) == RM_ERR_NOT_FOUND,
              "am unknown command reports not-found");

        bad = frame;
        bad.cmd = 0x100Eu; /* requires one payload byte */
        bad.payload_len = 0u;
        check(rm_frame_pack_a(&rm_wire_am, &bad, wire, sizeof(wire),
                              &wire_len) == RM_PROTO_OK,
              "am short command pack");
        check(am_app_feed(&app, wire, wire_len) == RM_ERR_LEN,
              "am table length reports len");

        group = app.params.record.group;
        bad = frame;
        bad.cmd = 0x1005u;
        bad.payload[0] = (uint8_t)((group + 1u) & 0x0Fu);
        bad.payload_len = 1u;
        check(rm_frame_pack_a(&rm_wire_am, &bad, wire, sizeof(wire),
                              &wire_len) == RM_PROTO_OK,
              "am group command pack");
        mock.flash_write_fail = true;
        check(am_app_feed(&app, wire, wire_len) == RM_ERR_IO,
              "am storage I/O error reports io");
        mock.flash_write_fail = false;
        check(app.params.record.group == group,
              "am failed storage keeps RAM value");
    }

    /* Other persistent setters must roll back and report I/O instead of
     * answering success or requesting a reset. */
    {
        uint8_t id_payload[2];
        uint8_t threshold[12];
        uint8_t old_id = app.params.record.robot_id;
        uint8_t old_type = app.params.record.robot_type;
        uint8_t old_bias[4];

        memcpy(old_bias, app.params.record.beat_bias, sizeof(old_bias));
        id_payload[0] = (uint8_t)(old_type + 1u);
        id_payload[1] = (uint8_t)(old_id + 1u);
        mock.flash_write_fail = true;
        check(am_app_dispatch(&app, 0x0004u, id_payload, sizeof(id_payload)) ==
                  RM_ERR_IO,
              "am 0x04 storage failure reported");
        check(app.params.record.robot_id == old_id &&
                  app.params.record.robot_type == old_type,
              "am 0x04 rollback");
        check(!mock.reset_called, "am 0x04 no reset on failure");

        const rm_frame_t heartbeat = {
            .kind = RM_FRAME_KIND_A, .cmd = 0x1500u, .sender = {1u, 0u},
            .receiver = {0xFFu, 0xFFu}, .robot = {3u, 7u},
            .payload_len = 1u
        };
        check(rm_frame_pack_a(&rm_wire_am, &heartbeat, wire, sizeof(wire),
                              &wire_len) == RM_PROTO_OK, "am 0x1500 pack");
        check(am_app_feed(&app, wire, wire_len) == RM_ERR_IO,
              "am 0x1500 storage failure reported");
        check(app.params.record.robot_id == old_id &&
                  app.params.record.robot_type == old_type,
              "am 0x1500 rollback");
        check(!mock.reset_called, "am 0x1500 no reset on failure");

        rm_put_le_f32(&threshold[0], 2.0f);
        rm_put_le_f32(&threshold[4], 3.0f);
        rm_put_le_f32(&threshold[8], 4.0f);
        check(am_app_dispatch(&app, 0x1017u, threshold, sizeof(threshold)) ==
                  RM_ERR_IO,
              "am 0x1017 storage failure reported");
        check(memcmp(app.params.record.beat_bias, old_bias,
                     sizeof(old_bias)) == 0,
              "am 0x1017 rollback");
        mock.flash_write_fail = false;
    }

    /* Filling the transport queue must surface an error to the feeder. */
    {
        int rc = RM_OK;
        unsigned k;

        check(rm_frame_pack_a(&rm_wire_am, &frame, wire, sizeof(wire),
                              &wire_len) == RM_PROTO_OK,
              "am reply request repack");
        for (k = 0u; k < RM_MOCK_TRANSPORT_DEPTH; ++k) {
            rc = am_app_feed(&app, wire, wire_len);
            if (rc != RM_OK) {
                break;
            }
        }
        check(rm_mock_transport_pending(&app.transport) ==
                  RM_MOCK_TRANSPORT_DEPTH,
              "am transport queue filled");
        check(am_app_feed(&app, wire, wire_len) == RM_ERR_OVERFLOW,
              "am queue-full feed reports overflow");
    }

    /* A dead front end fails the startup self-sample and must not publish a
     * detection window; a plausible signal then enables the attack path. */
    memset(adc, 0, sizeof(adc));
    check(am_app_on_samples(&app, adc, AM_ATTACK_SAMPLES, true) == RM_OK,
          "zero selfsample accepted");
    check(!app.attack.has_samples, "zero selfsample blocks attack");
    check(am_app_on_samples(&app, NULL, AM_ATTACK_SAMPLES, true) ==
              RM_ERR_PARAM,
          "null samples still rejected");
    check(am_app_on_samples(&app, adc, 0u, true) == RM_ERR_LEN,
          "zero block still rejected");

    /* A half window cannot satisfy the four-channel self-sample: the check
     * runs only when channels 2/3 have completed too. */
    {
        unsigned ch;
        size_t k;

        for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
            for (k = 0u; k < AM_ATTACK_SAMPLES; ++k) {
                app.adc_buf[ch * AM_ATTACK_SAMPLES + k] =
                    (uint16_t)(1000u + ch);
            }
        }
        mock_am_hal_fire_half(&mock);
        check(!app.attack.has_samples, "half window cannot pass selfsample");
    }

    for (i = 0u; i < AM_ATTACK_SAMPLES; ++i) {
        adc[i] = 2000u;
    }
    check(am_app_on_samples(&app, adc, AM_ATTACK_SAMPLES, true) == RM_OK,
          "am_app samples");
    check(app.attack.has_samples, "valid selfsample enables attack");
    check(am_app_poll(&app, 600u) == RM_OK, "am_app poll");

    /* Original channel-major 4x512 DMA: half covers channels 0..1, full
     * covers channels 2..3. */
    {
        unsigned ch;
        size_t k;

        for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
            uint16_t *dst = &app.adc_buf[ch * AM_ATTACK_SAMPLES];
            for (k = 0u; k < AM_ATTACK_SAMPLES; ++k) {
                dst[k] = (uint16_t)(1000u + ch);
            }
        }
        app.attack.ring[2][0] = 777u;
        app.attack.ring[3][0] = 888u;
        mock_am_hal_fire_half(&mock);
        check(app.attack.ring[0][0] == 1000u &&
                  app.attack.ring[1][0] == 1001u,
              "am dma half channels 0/1");
        check(app.attack.ring[2][0] == 777u &&
                  app.attack.ring[3][0] == 888u,
              "am dma half leaves channels 2/3");
        check(!app.attack.has_samples,
              "am dma half does not publish a partial window");
        mock_am_hal_fire_full(&mock);
        check(app.attack.ring[2][0] == 1002u &&
                  app.attack.ring[3][0] == 1003u,
              "am dma full channels 2/3");
        check(app.attack.ring[0][0] == 1000u &&
                  app.attack.ring[1][0] == 1001u,
              "am dma half channels retained");
        check(app.attack.has_samples, "am dma full publishes a window");
        {
            int found = 0;
            size_t ci;

            for (ci = 0u; ci < mock_am_hal_can_count(&mock); ++ci) {
                const mock_am_can_msg_t *msg =
                    mock_am_hal_can_at(&mock, ci);
                if ((msg != NULL) && (msg->id == 0x0100u)) {
                    found = 1;
                    check(rm_get_le16(&msg->data[0]) == 1000u &&
                              rm_get_le16(&msg->data[2]) == 1001u &&
                              rm_get_le16(&msg->data[4]) == 1002u &&
                              rm_get_le16(&msg->data[6]) == 1003u,
                          "am dma telemetry channels");
                }
            }
            check(found, "am dma telemetry 0x100");
        }
    }

    /* 0x1005=0xFF restarts a calibration window, consumes raw 0x250 steps
     * and finishes with the final group increment. */
    {
        uint8_t ff = 0xFFu;
        uint16_t samples[AM_ATTACK_CHANNELS * AM_ATTACK_SAMPLES];

        mock_am_hal_can_clear(&mock);
        check(am_app_dispatch(&app, 0x1005u, &ff, 1u) == RM_OK,
              "addressing start");
        check(app.commands.addressing_active &&
                  (app.params.record.group == 0xFFu),
              "addressing state 0xFF");
        mock.now_ms = 2000u;
        check(am_app_poll(&app, 2000u) == RM_OK, "addressing start poll");
        check(!app.adc_selfsample_done,
              "addressing restarts calibration");
        am_app_note_250(&app);
        mock.now_ms = 2001u;
        check(am_app_poll(&app, 2001u) == RM_OK, "addressing 250 poll");
        check((app.params.record.group == 0x00u) &&
                  (app.commands.addressing_steps == 1u),
              "addressing 250 step");
        memset(samples, 0, sizeof(samples));
        {
            size_t k;

            for (k = 0u; k < AM_ATTACK_SAMPLES; ++k) {
                samples[k] = 2000u;
            }
        }
        check(am_app_on_samples(&app, samples, AM_ATTACK_SAMPLES, true) ==
                  RM_OK,
              "addressing calibration samples");
        mock.now_ms = 2002u;
        check(am_app_poll(&app, 2002u) == RM_OK, "addressing complete poll");
        check(app.params.record.group == 1u, "addressing final group");
        check(app.commands.addressing_active,
              "addressing waits for delivery");
        check(!mock.reset_called, "addressing reset deferred");
        mock.now_ms = 2102u;
        check(am_app_poll(&app, 2102u) == RM_OK,
              "addressing delivery wait poll");
        check((!app.commands.addressing_active) && mock.reset_called,
              "addressing completion reset");
    }

    while (rm_mock_transport_pending(&app.transport) != 0u) {
        (void)rm_transport_read(&app.transport.base, wire, sizeof(wire));
    }
    test_mc_request(&app);
    printf("am_app: %s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
