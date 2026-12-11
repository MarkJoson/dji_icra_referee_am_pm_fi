#include "fi_proto.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fi/fi_commands.h"
#include "rm/proto/dispatch.h"
#include "rm/proto/frame.h"

typedef struct fi_proto_entry_desc {
    uint16_t cmd;
    uint16_t min_len;
    uint16_t max_len;
} fi_proto_entry_desc_t;

#define FI_PROTO_COUNT 10u

/* Must mirror k_cmd_table in fi_commands.c exactly; the protocol dispatcher
 * rejects a frame before the business entry would see the same length. */
static const fi_proto_entry_desc_t g_fi_desc[FI_PROTO_COUNT] = {
    {FI_CMD_SET_ADDRESS, 2u, 2u},
    {FI_CMD_SET_LED_MODE, 3u, 3u},
    {FI_CMD_LED_DIRECT, 4u, 4u},
    {FI_CMD_WRITE_DESC, FI_DESC_BLOCK_LEN, FI_DESC_BLOCK_LEN},
    {FI_CMD_READ_DESC, 0u, 0u},
    {FI_CMD_DEVICE_INFO, 0u, 0u},
    {FI_CMD_RESET, 0u, 0u},
    {FI_CMD_MODE, 0u, 1u},
    {FI_CMD_WRITE_UID, FI_RFID_UID_LEN, FI_RFID_UID_LEN},
    {FI_CMD_WRITE_MODE, 0u, 2u},
};

static rm_cmd_entry_t g_fi_entries[FI_PROTO_COUNT];
static fi_commands_t *g_fi_ctx;
static bool g_fi_bound;

static int fi_proto_handler(void *ctx, const rm_frame_t *frame)
{
    fi_commands_t *commands = (fi_commands_t *)ctx;
    fi_cmd_frame_t cmd_frame;
    rm_err_t rc;

    if ((commands == NULL) || (frame == NULL)) {
        return RM_PROTO_ERR_INVALID;
    }

    cmd_frame.cmd = frame->cmd;
    cmd_frame.flags = frame->flags;
    cmd_frame.robot_type = frame->robot.type;
    cmd_frame.robot_id = frame->robot.id;
    cmd_frame.receiver_type = frame->receiver.type;
    cmd_frame.receiver_id = frame->receiver.id;
    cmd_frame.sender_type = frame->sender.type;
    cmd_frame.sender_id = frame->sender.id;
    cmd_frame.seq = frame->seq;
    cmd_frame.payload = frame->payload;
    cmd_frame.payload_len = frame->payload_len;

    rc = fi_commands_handle(commands, &cmd_frame);
    if (rc == RM_OK) {
        return RM_PROTO_OK;
    }
    switch (rc) {
    case RM_ERR_LEN:
        return RM_PROTO_ERR_INVALID;
    case RM_ERR_PARAM:
        return RM_PROTO_ERR_CRYPTO;
    case RM_ERR_NOT_FOUND:
        return RM_PROTO_ERR_NO_HANDLER;
    default:
        return RM_PROTO_ERR_INVALID;
    }
}

void fi_proto_bind(fi_commands_t *ctx)
{
    size_t i;

    g_fi_ctx = ctx;
    for (i = 0u; i < FI_PROTO_COUNT; ++i) {
        g_fi_entries[i].cmd_id = g_fi_desc[i].cmd;
        g_fi_entries[i].min_len = g_fi_desc[i].min_len;
        g_fi_entries[i].max_len = g_fi_desc[i].max_len;
        g_fi_entries[i].handler = fi_proto_handler;
        g_fi_entries[i].flags = 0u;
    }
    g_fi_bound = true;
}

const rm_cmd_entry_t *fi_proto_table(size_t *count)
{
    if (count != NULL) {
        *count = g_fi_bound ? FI_PROTO_COUNT : 0u;
    }
    return g_fi_entries;
}

void *fi_proto_ctx(void)
{
    return g_fi_ctx;
}
