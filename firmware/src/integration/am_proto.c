#include "am_proto.h"

#include <stddef.h>
#include <stdint.h>

#include "am/am_commands.h"
#include "rm/proto/dispatch.h"
#include "rm/proto/frame.h"

static rm_cmd_entry_t g_am_entries[AM_CMD_COUNT];
static am_commands_ctx_t *g_am_ctx;
static bool g_am_bound;

static int am_proto_handler(void *ctx, const rm_frame_t *frame)
{
    am_commands_ctx_t *commands = (am_commands_ctx_t *)ctx;
    am_cmd_frame_t cmd_frame;
    uint8_t proto_err = 0u;
    rm_err_t rc;

    if ((commands == NULL) || (frame == NULL)) {
        return RM_PROTO_ERR_INVALID;
    }

    cmd_frame.cmd = frame->cmd;
    cmd_frame.payload = frame->payload;
    cmd_frame.len = frame->payload_len;
    cmd_frame.robot_type = frame->robot.type;
    cmd_frame.robot_id = frame->robot.id;
    cmd_frame.receiver_type = frame->receiver.type;
    cmd_frame.receiver_id = frame->receiver.id;
    cmd_frame.sender_type = frame->sender.type;
    cmd_frame.sender_id = frame->sender.id;
    cmd_frame.seq = frame->seq;
    cmd_frame.flags = frame->flags;
    cmd_frame.kind = frame->kind;

    rc = am_commands_dispatch(commands, &cmd_frame, &proto_err);
    if (rc == RM_OK) {
        return RM_PROTO_OK;
    }
    return (proto_err != 0u) ? (int)proto_err : RM_PROTO_ERR_INVALID;
}

void am_proto_bind(am_commands_ctx_t *ctx)
{
    size_t i;

    g_am_ctx = ctx;
    for (i = 0u; i < AM_CMD_COUNT; ++i) {
        g_am_entries[i].cmd_id = am_cmd_table[i].cmd;
        g_am_entries[i].min_len = am_cmd_table[i].min_len;
        g_am_entries[i].max_len = am_cmd_table[i].max_len;
        g_am_entries[i].handler = am_proto_handler;
        g_am_entries[i].flags = 0u;
    }
    g_am_bound = true;
}

const rm_cmd_entry_t *am_proto_table(size_t *count)
{
    if (count != NULL) {
        *count = g_am_bound ? AM_CMD_COUNT : 0u;
    }
    return g_am_entries;
}

void *am_proto_ctx(void)
{
    return g_am_ctx;
}
