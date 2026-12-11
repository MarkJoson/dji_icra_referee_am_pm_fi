#include "pm_proto.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "pm/pm_commands.h"
#include "rm/core/endian.h"
#include "rm/proto/dispatch.h"
#include "rm/proto/frame.h"

static rm_cmd_entry_t g_pm_entries[64];
static size_t g_pm_count;
static pm_cmd_ctx_t *g_pm_ctx;
static bool g_pm_bound;

static int pm_proto_handler(void *ctx, const rm_frame_t *frame)
{
    pm_cmd_ctx_t *commands = (pm_cmd_ctx_t *)ctx;
    rm_err_t rc;

    if ((commands == NULL) || (frame == NULL)) {
        return RM_PROTO_ERR_INVALID;
    }
    rc = pm_commands_dispatch_frame(commands, frame->sender, frame->cmd,
                                    frame->payload, frame->payload_len);
    if (rc == RM_OK) {
        return RM_PROTO_OK;
    }
    return (int)pm_commands_error_code(rc);
}

void pm_proto_bind(pm_cmd_ctx_t *ctx)
{
    size_t count = 0u;
    const pm_cmd_entry_t *table = pm_commands_table(&count);
    size_t i;

    g_pm_ctx = ctx;
    if (count > (sizeof(g_pm_entries) / sizeof(g_pm_entries[0]))) {
        count = sizeof(g_pm_entries) / sizeof(g_pm_entries[0]);
    }
    g_pm_count = 0u;
    for (i = 0u; i < count; ++i) {
        rm_cmd_entry_t *dst;

        if (table[i].a5_only != 0u) {
            continue;
        }
        dst = &g_pm_entries[g_pm_count++];
        dst->cmd_id = table[i].cmd;
        dst->min_len = table[i].min_len;
        dst->max_len = table[i].max_len;
        dst->handler = pm_proto_handler;
        dst->flags = 0u;
    }
    count = g_pm_count;
    /* rm_dispatch_find binary-searches; the vendor registration order is not
     * sorted (0xE* follow 0x1813), so sort the bridge copy. */
    for (i = 1u; i < count; ++i) {
        rm_cmd_entry_t key = g_pm_entries[i];
        size_t j = i;
        while ((j > 0u) && (g_pm_entries[j - 1u].cmd_id > key.cmd_id)) {
            g_pm_entries[j] = g_pm_entries[j - 1u];
            --j;
        }
        g_pm_entries[j] = key;
    }
    g_pm_count = count;
    g_pm_bound = true;
}

const rm_cmd_entry_t *pm_proto_table(size_t *count)
{
    if (count != NULL) {
        *count = g_pm_bound ? g_pm_count : 0u;
    }
    return g_pm_entries;
}

void *pm_proto_ctx(void)
{
    return g_pm_ctx;
}

static rm_err_t send_wire(pm_proto_uplink_t *uplink, const pm_hal_t *hal,
                          const uint8_t *wire, size_t len)
{
    return uplink->route != NULL ? uplink->route(wire, len) :
           pm_hal_uart_send(hal, PM_UART_PROTOCOL, wire, len);
}

rm_err_t pm_proto_send_uplink(pm_proto_uplink_t *uplink, const pm_hal_t *hal,
                              const pm_cmd_state_t *state, rm_addr_t receiver,
                              uint16_t cmd, const uint8_t *payload, size_t len)
{
    rm_frame_t frame = {0};
    uint8_t wire[RM_PROTO_MAX_WIRE_LEN];
    size_t wire_len = 0u;
    rm_proto_err_t pack_rc;
    rm_err_t rc;

    if ((len > sizeof(frame.payload)) || ((payload == NULL) && (len != 0u)) ||
        ((cmd == PM_CMD_POWER_STATUS) && (len != PM_POWER_CHANNELS))) {
        return RM_ERR_PARAM;
    }
    frame.seq = uplink->next_seq++;
    frame.robot.type = (state != NULL) ? state->robot_type : 0xFFu;
    frame.robot.id = (state != NULL) ? state->robot_id : 0xFFu;
    frame.receiver = receiver;
    frame.sender.type = PM_PROTO_LOCAL_TYPE;
    frame.sender.id = PM_PROTO_LOCAL_ID;
    frame.cmd = cmd;
    frame.payload_len = (uint16_t)len;
    if (len != 0u) {
        memcpy(frame.payload, payload, len);
    }
    switch (cmd) {
    case PM_CMD_ADDR_1500:
    case PM_CMD_STUDENT_UPLINK:
    case PM_CMD_POWER_STATUS:
    case PM_CMD_POWER_VALUES:
    case PM_CMD_CALIB_DUMP:
    case PM_CMD_CALIB_APPLY:
    case PM_CMD_LOOPBACK_TEST:
    case PM_CMD_EXT_CAN_FORWARD:
        frame.kind = RM_FRAME_KIND_B;
        frame.len_flags = 1u;
        frame.flags = RM_FRAME_ACK_REQ;
        if (cmd == PM_CMD_POWER_VALUES) {
            frame.flags |= 2u;
        }
        pack_rc = rm_frame_pack_b(&rm_wire_pm, &frame, wire, sizeof(wire),
                                   &wire_len);
        break;
    default:
        pack_rc = rm_frame_pack_a(&rm_wire_pm, &frame, wire, sizeof(wire),
                                   &wire_len);
        break;
    }
    if ((pack_rc != RM_PROTO_OK) &&
        ((pack_rc != RM_PROTO_ERR_CRYPTO) || (wire_len == 0u))) {
        return RM_ERR_IO;
    }
    /* A newly generated snapshot supersedes any older pending status. */
    if (cmd == PM_CMD_POWER_STATUS) {
        uplink->status_len = 0u;
        if (wire_len > sizeof(uplink->status_wire)) {
            return RM_ERR_LEN;
        }
    }
    struct pm_diag_pending *pending = NULL;
    if (cmd == PM_CMD_CALIB_APPLY || cmd == PM_CMD_LOOPBACK_TEST) {
        if (wire_len != sizeof(uplink->diag[0].wire)) {
            return RM_ERR_LEN;
        }
        for (size_t i = 0; i < sizeof(uplink->diag) / sizeof(uplink->diag[0]); ++i) {
            if (!uplink->diag[i].remaining) {
                pending = &uplink->diag[i];
                break;
            }
        }
        if (pending == NULL) {
            return RM_ERR_BUSY;
        }
    }
    rc = send_wire(uplink, hal, wire, wire_len);
    if (rc == RM_OK && pending != NULL) {
        memcpy(pending->wire, wire, wire_len);
        pending->remaining = 2;
        pending->last_ms = pm_hal_now_ms(hal);
        pending->cmd = cmd;
        pending->peer = receiver;
        pending->seq = frame.seq;
    }
    if ((rc == RM_OK) && (cmd == PM_CMD_POWER_STATUS)) {
        memcpy(uplink->status_wire, wire, wire_len);
        uplink->status_len = wire_len;
        uplink->status_seq = frame.seq;
        uplink->status_peer = frame.receiver;
        uplink->status_sent_ms = pm_hal_now_ms(hal);
    }
    return rc;
}

void pm_proto_handle_ack(pm_proto_uplink_t *uplink, const rm_frame_t *frame)
{
    if (frame->kind == RM_FRAME_KIND_B && frame->flags == RM_FRAME_ACK_RESP &&
        frame->payload_len == RM_FRAME_ACK_PAYLOAD_LEN) {
        for (size_t i = 0; i < sizeof(uplink->diag) / sizeof(uplink->diag[0]); ++i) {
            struct pm_diag_pending *d = &uplink->diag[i];
            if (d->cmd == frame->cmd && d->seq == rm_get_le16(frame->payload) &&
                d->peer.type == frame->sender.type && d->peer.id == frame->sender.id) {
                d->remaining = 0u;
            }
        }
    }
    if ((uplink->status_len != 0u) && (frame->kind == RM_FRAME_KIND_B) &&
        (frame->flags == RM_FRAME_ACK_RESP) &&
        (frame->cmd == PM_CMD_POWER_STATUS) &&
        (frame->payload_len == RM_FRAME_ACK_PAYLOAD_LEN) &&
        (frame->sender.type == uplink->status_peer.type) &&
        (frame->sender.id == uplink->status_peer.id) &&
        (rm_get_le16(frame->payload) == uplink->status_seq)) {
        uplink->status_len = 0u;
    }
}

rm_err_t pm_proto_poll_uplink(pm_proto_uplink_t *uplink, const pm_hal_t *hal)
{
    size_t len = uplink->status_len;
    uint32_t now = pm_hal_now_ms(hal);
    for (size_t i = 0; i < sizeof(uplink->diag) / sizeof(uplink->diag[0]); ++i) {
        struct pm_diag_pending *d = &uplink->diag[i];
        if (d->remaining && now - d->last_ms >= 500u &&
            send_wire(uplink, hal, d->wire, sizeof(d->wire)) == RM_OK) {
            d->last_ms = now;
            --d->remaining;
        }
    }

    if ((len == 0u) || ((pm_hal_now_ms(hal) - uplink->status_sent_ms) < 500u)) {
        return RM_OK;
    }
    uplink->status_len = 0u;
    return send_wire(uplink, hal, uplink->status_wire, len);
}
