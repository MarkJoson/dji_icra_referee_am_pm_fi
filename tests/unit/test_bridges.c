#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "am_proto.h"
#include "fi_proto.h"
#include "pm_proto.h"
#include "rm/core/endian.h"
#include "rm/proto/dispatch.h"
#include "rm/proto/router.h"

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

typedef struct pm_capture {
    uint32_t now;
    unsigned sent;
    size_t len;
    uint8_t wire[RM_PROTO_MAX_WIRE_LEN];
    pm_proto_uplink_t *uplink;
    const pm_cmd_state_t *state;
} pm_capture_t;

static uint32_t capture_now(void *user)
{
    return ((pm_capture_t *)user)->now;
}

static rm_err_t capture_uart(uint8_t port, const uint8_t *data, size_t len,
                             void *user)
{
    pm_capture_t *capture = (pm_capture_t *)user;

    if ((port != PM_UART_PROTOCOL) || (len > sizeof(capture->wire))) {
        return RM_ERR_PARAM;
    }
    capture->len = len;
    memcpy(capture->wire, data, len);
    ++capture->sent;
    return RM_OK;
}

static rm_err_t capture_frame(rm_addr_t receiver, uint16_t cmd,
                              const uint8_t *payload, size_t len, void *user)
{
    static const pm_hal_ops_t ops = {.now_ms = capture_now,
                                    .uart_send = capture_uart};
    pm_capture_t *capture = (pm_capture_t *)user;
    const pm_hal_t hal = {.ops = &ops, .user = capture};

    return pm_proto_send_uplink(capture->uplink, &hal, capture->state, receiver,
                                cmd, payload, len);
}

static void test_pm_addressed_reply(void)
{
    static const rm_addr_t senders[] = {{1u, 0u}, {0x81u, 0x43u}};
    static const pm_hal_ops_t ops = {.frame_send = capture_frame};
    pm_proto_uplink_t uplink = {0};
    pm_cmd_ctx_t ctx;
    pm_capture_t capture = {.uplink = &uplink, .state = &ctx.state};
    const pm_hal_t hal = {.ops = &ops, .user = &capture};
    const rm_cmd_entry_t *table;
    size_t count;
    rm_frame_t request = {.receiver = {PM_PROTO_LOCAL_TYPE, PM_PROTO_LOCAL_ID},
                          .cmd = PM_CMD_DEVICE_INFO};
    rm_frame_t reply;
    size_t used;

    pm_commands_init(&ctx, &hal, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    pm_proto_bind(&ctx);
    table = pm_proto_table(&count);
    for (size_t i = 0u; i < sizeof(senders) / sizeof(senders[0]); ++i) {
        request.sender = senders[i];
        check(rm_dispatch_invoke(table, count, &ctx, &request) == RM_PROTO_OK,
              "PM dispatches 0x0080 request");
        check(rm_frame_parse(&rm_wire_pm, capture.wire, capture.len, &reply,
                             &used) == RM_PROTO_OK && used == capture.len &&
                  reply.kind == RM_FRAME_KIND_A && reply.cmd == PM_CMD_DEVICE_INFO &&
                  reply.payload_len == 24u && reply.receiver.type == senders[i].type &&
                  reply.receiver.id == senders[i].id,
              "PM 0x0080 reply carries full requester address");
    }
    pm_protection_t protection = {0};
    ctx.prot = &protection;
    check(pm_commands_send_1805(&ctx) == RM_OK &&
              rm_frame_parse(&rm_wire_pm, capture.wire, capture.len, &reply,
                             &used) == RM_PROTO_OK &&
              reply.cmd == PM_CMD_POWER_VALUES && reply.receiver.type == 1u &&
              reply.receiver.id == 0u,
          "PM periodic telemetry remains directed at MC after a query");
}

static void test_pm_service_replies(void)
{
    const pm_hal_ops_t ops = {.frame_send = capture_frame, .now_ms = capture_now};
    pm_proto_uplink_t up = {0};
    pm_cmd_ctx_t ctx;
    pm_capture_t cap = {.now = 1234, .uplink = &up, .state = &ctx.state};
    const pm_hal_t hal = {.ops = &ops, .user = &cap};
    pm_commands_init(&ctx, &hal, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    rm_addr_t mc = {1,0};
    rm_frame_t out;
    size_t used;
    check(pm_commands_dispatch_frame(&ctx, mc, 0x2f, NULL, 0) == RM_OK &&
          rm_frame_parse(&rm_wire_pm, cap.wire, cap.len, &out, &used) == RM_PROTO_OK &&
          out.payload_len == 256 && out.payload[255] == 0, "full PM stats buffer");
    uint8_t payload[28] = {0};
    payload[22] = 2;
    payload[23] = 2;
    payload[24] = 3;
    check(pm_commands_dispatch_frame(&ctx, mc, 0x100, payload, sizeof(payload)) == RM_OK &&
          rm_frame_parse(&rm_wire_pm, cap.wire,cap.len,&out,&used) == RM_PROTO_OK &&
          out.receiver.type == 2 && out.receiver.id == 0x43 &&
          rm_get_le32(out.payload + 14) == 1234, "embedded destination and forward time");
    check(pm_commands_dispatch_frame(&ctx, out.receiver, 0x100, payload, sizeof(payload)) == RM_OK &&
          rm_frame_parse(&rm_wire_pm, cap.wire,cap.len,&out,&used) == RM_PROTO_OK &&
          out.receiver.type == 1 && out.payload[25] == 2 && out.payload[26] == 2 &&
          out.payload[27] == 3 && rm_get_le32(out.payload + 18) == 1234,
          "reverse path fills source and timestamp");
}

static void test_pm_uplink(void)
{
    const pm_hal_ops_t ops = {.now_ms = capture_now, .uart_send = capture_uart};
    pm_capture_t capture = {0};
    const pm_hal_t hal = {.ops = &ops, .user = &capture};
    pm_proto_uplink_t uplink = {0};
    const pm_cmd_state_t state = {.robot_type = 3u, .robot_id = 7u};
    const rm_local_addr_t local = {PM_PROTO_LOCAL_TYPE, PM_PROTO_LOCAL_ID};
    const uint8_t status[] = {1u, 2u, 1u};
    uint8_t values[48] = {0};
    rm_frame_t frame = {.receiver = {0x0Fu, 0u}};
    size_t consumed = 0u;

    check(rm_router_accept_frame(&local, &frame), "PM accepts MC module address");
    rm_put_le_f32(&values[0], 24.0f);
    rm_put_le_f32(&values[4], 2.5f);
    check(pm_proto_send_uplink(&uplink, &hal, &state, PM_MC_ADDR, PM_CMD_POWER_VALUES,
                               values, sizeof(values)) == RM_OK &&
              rm_frame_parse(&rm_wire_pm, capture.wire, capture.len, &frame,
                             &consumed) == RM_PROTO_OK &&
              frame.flags == (RM_FRAME_ACK_REQ | 2u) &&
              frame.robot.type == 3u && frame.robot.id == 7u &&
              frame.sender.type == 0x0Fu && frame.sender.id == 0u &&
              frame.cmd == PM_CMD_POWER_VALUES && frame.payload_len == 48u &&
              memcmp(frame.payload, values, sizeof(values)) == 0,
          "PM 0x1805 emits encrypted B frame with MC identity and little-endian values");

    check(pm_proto_send_uplink(&uplink, &hal, &state, PM_MC_ADDR, PM_CMD_POWER_STATUS,
                               status, sizeof(status)) == RM_OK &&
              rm_frame_parse(&rm_wire_pm, capture.wire, capture.len, &frame,
                             &consumed) == RM_PROTO_OK &&
              frame.flags == RM_FRAME_ACK_REQ,
          "PM status requests a transport ACK");
    uint16_t first_seq = frame.seq;
    capture.now = 499u;
    check(pm_proto_poll_uplink(&uplink, &hal) == RM_OK && capture.sent == 2u,
          "PM waits 500 ms before retry");
    capture.now = 500u;
    check(pm_proto_poll_uplink(&uplink, &hal) == RM_OK && capture.sent == 3u &&
              rm_frame_parse(&rm_wire_pm, capture.wire, capture.len, &frame,
                             &consumed) == RM_PROTO_OK && frame.seq == first_seq,
          "PM retries with the original sequence");
    capture.now = 1000u;
    check(pm_proto_poll_uplink(&uplink, &hal) == RM_OK && capture.sent == 3u,
          "PM retries status at most once");

    check(pm_proto_send_uplink(&uplink, &hal, &state, PM_MC_ADDR, PM_CMD_POWER_STATUS,
                               status, sizeof(status)) == RM_OK,
          "PM new status sent");
    frame = (rm_frame_t){.kind = RM_FRAME_KIND_B, .cmd = PM_CMD_POWER_STATUS,
                         .flags = RM_FRAME_ACK_RESP, .sender = {1u, 0u},
                         .payload_len = 2u};
    rm_put_le16(frame.payload, first_seq);
    pm_proto_handle_ack(&uplink, &frame);
    check(uplink.status_len != 0u, "PM ignores old sequence ACK");
    rm_put_le16(frame.payload, uplink.status_seq);
    frame.sender.type = 2u;
    pm_proto_handle_ack(&uplink, &frame);
    check(uplink.status_len != 0u, "PM ignores ACK from another module");
    frame.sender.type = 1u;
    frame.cmd = PM_CMD_EXT_CAN_FORWARD;
    pm_proto_handle_ack(&uplink, &frame);
    check(uplink.status_len != 0u, "PM ignores ACK for another command");
    frame.cmd = PM_CMD_POWER_STATUS;
    pm_proto_handle_ack(&uplink, &frame);
    capture.now = 1500u;
    check(pm_proto_poll_uplink(&uplink, &hal) == RM_OK && capture.sent == 4u,
          "PM matching transport ACK cancels status retry");

    const uint8_t latest_status[] = {2u, 1u, 2u};
    check(pm_proto_send_uplink(&uplink, &hal, &state, PM_MC_ADDR, PM_CMD_POWER_STATUS,
                               status, sizeof(status)) == RM_OK,
          "PM sends another status");
    first_seq = uplink.status_seq;
    capture.now = 1750u;
    check(pm_proto_send_uplink(&uplink, &hal, &state, PM_MC_ADDR, PM_CMD_POWER_STATUS,
                               latest_status, sizeof(latest_status)) == RM_OK,
          "PM sends newer status before the previous deadline");
    rm_put_le16(frame.payload, first_seq);
    pm_proto_handle_ack(&uplink, &frame);
    capture.now = 2000u;
    check(pm_proto_poll_uplink(&uplink, &hal) == RM_OK && capture.sent == 6u,
          "PM supersedes the previous retry deadline");
    capture.now = 2250u;
    check(pm_proto_poll_uplink(&uplink, &hal) == RM_OK && capture.sent == 7u &&
              rm_frame_parse(&rm_wire_pm, capture.wire, capture.len, &frame,
                             &consumed) == RM_PROTO_OK &&
              frame.seq != first_seq && frame.payload_len == sizeof(latest_status) &&
              memcmp(frame.payload, latest_status, sizeof(latest_status)) == 0,
          "PM retries the latest status after an old ACK");

    const uint8_t student_data[] = {0x03u, 0x01u, 0x42u};
    check(pm_proto_send_uplink(&uplink, &hal, &state, PM_MC_ADDR,
                               PM_CMD_STUDENT_UPLINK, student_data,
                               sizeof(student_data)) == RM_OK &&
              rm_frame_parse(&rm_wire_pm, capture.wire, capture.len, &frame,
                             &consumed) == RM_PROTO_OK &&
              frame.kind == RM_FRAME_KIND_B && frame.flags == RM_FRAME_ACK_REQ &&
              frame.receiver.type == 1u && frame.receiver.id == 0u &&
              frame.cmd == PM_CMD_STUDENT_UPLINK &&
              frame.payload_len == sizeof(student_data) &&
              memcmp(frame.payload, student_data, sizeof(student_data)) == 0,
          "PM 0x1800 emits a B frame requesting ACK");
    capture.now += 500u;
    check(pm_proto_poll_uplink(&uplink, &hal) == RM_OK && capture.sent == 8u,
          "PM 0x1800 does not enter the status retry queue");
}

static void test_pm_diagnostic_retries(void)
{
    static const pm_hal_ops_t ops = {.now_ms = capture_now, .uart_send = capture_uart};
    pm_proto_uplink_t up = {0};
    pm_capture_t capture = {0};
    const pm_hal_t hal = {.ops = &ops, .user = &capture};
    rm_addr_t peer = {1, 0};
    uint8_t data[104] = {1};
    rm_frame_t f;
    size_t used;
    for (uint16_t cmd = 0x1811; cmd <= 0x1813; ++cmd) {
        size_t len = cmd == 0x1811 ? sizeof(data) : 1;
        check(pm_proto_send_uplink(&up, &hal, NULL, peer, cmd, data, len) == RM_OK,
              "diagnostic submitted");
        check(rm_frame_parse(&rm_wire_pm, capture.wire, capture.len, &f, &used) == RM_PROTO_OK &&
              f.kind == RM_FRAME_KIND_B && f.flags == RM_FRAME_ACK_REQ &&
              f.cmd == cmd && f.payload_len == len, "diagnostic B reply");
    }
    rm_frame_t ack = {.cmd = 0x1813, .sender = {0x81,0}, .kind = RM_FRAME_KIND_B,
                      .flags = RM_FRAME_ACK_RESP, .payload_len = RM_FRAME_ACK_PAYLOAD_LEN};
    rm_put_le16(ack.payload, f.seq);
    pm_proto_handle_ack(&up, &ack);
    capture.now = 499;
    (void)pm_proto_poll_uplink(&up, &hal);
    check(capture.sent == 3, "no early retry");
    capture.now = 500;
    (void)pm_proto_poll_uplink(&up, &hal);
    check(capture.sent == 5, "only status diagnostics retry");
    ack.sender = peer;
    pm_proto_handle_ack(&up, &ack);
    capture.now = 1000;
    (void)pm_proto_poll_uplink(&up, &hal);
    check(capture.sent == 6 && rm_get_le16(capture.wire + 13) == 0x1812,
          "matching ACK cancels just its diagnostic");
    capture.now = 1500;
    (void)pm_proto_poll_uplink(&up, &hal);
    check(capture.sent == 6, "at most three attempts");
}

int main(void)
{
    static const uint16_t pm_ids[] = {
        0x0004u, 0x002Fu, 0x0031u, 0x0032u, 0x0080u, 0x0085u, 0x0100u,
        0x1200u, 0x1204u, 0x1500u, 0x1700u,
        0x1801u, 0x1802u, 0x1804u, 0x1806u, 0x1808u, 0x1809u, 0x1811u,
        0x1812u, 0x1813u, 0x00E1u, 0x00E3u,
        0x00E5u, 0x00E7u, 0x00E9u, 0x00EBu, 0x00EDu, 0x00EFu,
    };
    pm_cmd_ctx_t pm_ctx;
    fi_commands_t fi_ctx;
    am_commands_ctx_t am_ctx;
    const rm_cmd_entry_t *table;
    size_t count = 0u;
    size_t i;

    memset(&pm_ctx, 0, sizeof(pm_ctx));
    pm_proto_bind(&pm_ctx);
    table = pm_proto_table(&count);
    check(count == 28u, "pm table count (A5-only ids excluded)");
    check(rm_dispatch_table_is_sorted(table, count), "pm table sorted");
    for (i = 0u; i < (sizeof(pm_ids) / sizeof(pm_ids[0])); ++i) {
        if (rm_dispatch_find(table, count, pm_ids[i]) == NULL) {
            printf("FAIL: pm dispatch missing 0x%04x\n", pm_ids[i]);
            failures++;
        }
    }
    check(rm_dispatch_find(table, count, 0x0103u) == NULL,
          "pm 0x0103 is A5-only");
    check(rm_dispatch_find(table, count, 0x0301u) == NULL,
          "pm 0x0301 is A5-only");
    check(rm_dispatch_find(table, count, 0x0305u) == NULL,
          "pm 0x0305 is A5-only");

    memset(&fi_ctx, 0, sizeof(fi_ctx));
    fi_proto_bind(&fi_ctx);
    table = fi_proto_table(&count);
    check(rm_dispatch_table_is_sorted(table, count), "fi table sorted");
    {
        static const struct {
            uint16_t cmd;
            uint16_t min_len;
            uint16_t max_len;
        } fi_lens[] = {
            {0x0004u, 2u, 2u},
            {0x0005u, 3u, 3u},
            {0x002Bu, 4u, 4u},
            {0x0031u, 0x15u, 0x15u},
            {0x0032u, 0u, 0u},
            {0x0080u, 0u, 0u},
            {0x0085u, 0u, 0u},
            {0x1500u, 0u, 1u},
            {0x1605u, 8u, 8u},
            {0x1606u, 0u, 2u}
        };
        size_t j;

        for (j = 0u; j < (sizeof(fi_lens) / sizeof(fi_lens[0])); ++j) {
            const rm_cmd_entry_t *e =
                rm_dispatch_find(table, count, fi_lens[j].cmd);
            if ((e == NULL) || (e->min_len != fi_lens[j].min_len) ||
                (e->max_len != fi_lens[j].max_len)) {
                printf("FAIL: fi 0x%04x length %u..%u\n", fi_lens[j].cmd,
                       (unsigned)fi_lens[j].min_len,
                       (unsigned)fi_lens[j].max_len);
                failures++;
            }
        }
    }

    memset(&am_ctx, 0, sizeof(am_ctx));
    am_proto_bind(&am_ctx);
    table = am_proto_table(&count);
    check(rm_dispatch_table_is_sorted(table, count), "am table sorted");
    check(rm_dispatch_find(table, count, 0x0080u) != NULL, "am 0x80 found");

    test_pm_uplink();
    test_pm_diagnostic_retries();
    test_pm_service_replies();
    test_pm_addressed_reply();
    printf("bridges: %s (%d failures)\n", failures == 0 ? "PASS" : "FAIL",
           failures);
    return failures == 0 ? 0 : 1;
}
