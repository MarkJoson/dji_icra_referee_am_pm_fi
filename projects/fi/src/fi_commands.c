#include "fi/fi_commands.h"

#include <string.h>

#include "fi/fi_report.h"
#include "rm/proto/protocol_constants.h"

/* Reply command word emitted for a 0x32 read-descriptor request. */
#define FI_CMD_READ_DESC_REPLY 0x0033u

typedef struct {
    uint16_t cmd;
    size_t min_len;
    size_t max_len;
    rm_err_t (*handler)(fi_commands_t *cmds, const fi_cmd_frame_t *frame);
} fi_cmd_entry_t;

static rm_err_t cmd_set_address(fi_commands_t *cmds,
                                const fi_cmd_frame_t *frame)
{
    /* 080057CE -> 08006E44: robot address from payload, receiver 4/0. */
    cmds->robot_type = frame->payload[0];
    cmds->robot_id = frame->payload[1];
    cmds->local_type = 4u;
    cmds->local_id = 0u;
    return RM_OK;
}

static rm_err_t cmd_set_led_mode(fi_commands_t *cmds,
                                 const fi_cmd_frame_t *frame)
{
    if (cmds->led == NULL) {
        return RM_ERR_PARAM;
    }
    return fi_led_set_mode(cmds->led, frame->payload[0], frame->payload[1],
                           frame->payload[2]);
}

static rm_err_t cmd_led_direct(fi_commands_t *cmds,
                               const fi_cmd_frame_t *frame)
{
    if (cmds->led == NULL) {
        return RM_ERR_PARAM;
    }
    return fi_led_direct(cmds->led, frame->payload);
}

static rm_err_t cmd_write_descriptor(fi_commands_t *cmds,
                                     const fi_cmd_frame_t *frame)
{
    rm_err_t err;

    if ((cmds->desc == NULL) || (!cmds->desc->available)) {
        return RM_ERR_STATE;
    }
    {
        uint8_t old[FI_DESC_BLOCK_LEN];

        memcpy(old, cmds->desc->raw + FI_DESC_BLOCK_OFF, sizeof(old));
        err = fi_descriptor_set_block(cmds->desc, frame->payload);
        if (err != RM_OK) {
            return err;
        }
        err = fi_descriptor_save(cmds->desc);
        if (err != RM_OK) {
            memcpy(cmds->desc->raw + FI_DESC_BLOCK_OFF, old, sizeof(old));
        }
        return err;
    }
}

static rm_err_t cmd_read_descriptor(fi_commands_t *cmds,
                                    const fi_cmd_frame_t *frame)
{
    uint8_t block[FI_DESC_BLOCK_LEN];
    rm_err_t err;

    (void)frame;
    if ((cmds->desc == NULL) || (!cmds->desc->available)) {
        return RM_ERR_STATE;
    }
    err = fi_descriptor_get_block(cmds->desc, block);
    if (err != RM_OK) {
        return err;
    }
    if (cmds->reply == NULL) {
        return RM_OK;
    }
    return cmds->reply(cmds->reply_ctx, FI_CMD_READ_DESC_REPLY,
                       FI_REPORT_FLAGS_XTEA, block, sizeof(block));
}

static rm_err_t cmd_device_info(fi_commands_t *cmds,
                                const fi_cmd_frame_t *frame)
{
    uint8_t info[FI_DESC_INFO_LEN];

    (void)frame;
    if ((cmds->desc == NULL) || (!cmds->desc->available)) {
        return RM_ERR_STATE;
    }
    if (fi_descriptor_get_info(cmds->desc, info) != RM_OK) {
        return RM_ERR_PARAM;
    }
    if (cmds->reply == NULL) {
        return RM_OK;
    }
    return cmds->reply(cmds->reply_ctx, FI_CMD_DEVICE_INFO, 0u, info,
                       sizeof(info));
}

static rm_err_t cmd_reset(fi_commands_t *cmds, const fi_cmd_frame_t *frame)
{
    (void)frame;
    cmds->reset_requested = true;
    return RM_OK;
}

static rm_err_t cmd_mode(fi_commands_t *cmds, const fi_cmd_frame_t *frame)
{
    uint8_t mode = 0u;
    rm_err_t err;

    /* 08004D34 uses B-frame sender type and robot id, not payload bytes. */
    if (frame->sender_type != 1u) {
        return RM_OK;
    }
    if ((frame->robot_id >= 1u) && (frame->robot_id <= 99u)) {
        mode = 1u;
    } else if ((frame->robot_id >= 101u) && (frame->robot_id <= 199u)) {
        mode = 2u;
    } else {
        return RM_OK;
    }

    if ((cmds->desc == NULL) || (!cmds->desc->available)) {
        return RM_ERR_STATE;
    }
    if (fi_descriptor_mode(cmds->desc) == mode) {
        return RM_OK;
    }
    {
        uint8_t old_mode = fi_descriptor_mode(cmds->desc);

        err = fi_descriptor_set_mode(cmds->desc, mode);
        if (err != RM_OK) {
            return err;
        }
        err = fi_descriptor_save(cmds->desc);
        if (err != RM_OK) {
            cmds->desc->raw[FI_DESC_MODE_OFF] = old_mode;
        }
        return err;
    }
}

static rm_err_t cmd_write_uid(fi_commands_t *cmds,
                              const fi_cmd_frame_t *frame)
{
    memcpy(cmds->write_uid, frame->payload, FI_RFID_UID_LEN);
    cmds->write_pending = true;
    cmds->read_pending = false;
    if (cmds->desc != NULL) {
        fi_descriptor_set_pending(cmds->desc, true, false);
    }
    return RM_OK;
}

static rm_err_t cmd_write_mode(fi_commands_t *cmds,
                               const fi_cmd_frame_t *frame)
{
    rm_err_t err;

    if (frame->payload_len == 1u) {
        return RM_ERR_LEN;
    }
    if (frame->payload_len == 0u) {
        fi_descriptor_set_pending(cmds->desc, false, true);
        cmds->write_pending = false;
        cmds->read_pending = true;
        return RM_OK;
    }
    if (cmds->desc == NULL) {
        return RM_ERR_PARAM;
    }
    err = fi_descriptor_set_request(cmds->desc, frame->payload[0],
                                    frame->payload[1], frame->sender_type,
                                    frame->sender_id);
    /* 0x1606 installs a record access request; it must not replay the UID
     * saved by an earlier 0x1605.  The mode switch happens even when the
     * block/half selectors are rejected, matching the reference order. */
    cmds->write_pending = false;
    cmds->read_pending = true;
    return err;
}

static const fi_cmd_entry_t k_cmd_table[] = {
    {FI_CMD_SET_ADDRESS, 2u, 2u, cmd_set_address},
    {FI_CMD_SET_LED_MODE, 3u, 3u, cmd_set_led_mode},
    {FI_CMD_LED_DIRECT, 4u, 4u, cmd_led_direct},
    {FI_CMD_WRITE_DESC, FI_DESC_BLOCK_LEN, FI_DESC_BLOCK_LEN,
     cmd_write_descriptor},
    {FI_CMD_READ_DESC, 0u, 0u, cmd_read_descriptor},
    {FI_CMD_DEVICE_INFO, 0u, 0u, cmd_device_info},
    {FI_CMD_RESET, 0u, 0u, cmd_reset},
    {FI_CMD_MODE, 0u, 1u, cmd_mode},
    {FI_CMD_WRITE_UID, FI_RFID_UID_LEN, FI_RFID_UID_LEN, cmd_write_uid},
    {FI_CMD_WRITE_MODE, 0u, 2u, cmd_write_mode},
};

void fi_commands_init(fi_commands_t *cmds, const fi_hal_t *hal,
                      fi_rfid_t *rfid, fi_led_t *led, fi_descriptor_t *desc,
                      fi_cmd_reply_fn reply, void *reply_ctx)
{
    if (cmds == NULL) {
        return;
    }
    memset(cmds, 0, sizeof(*cmds));
    cmds->hal = hal;
    cmds->rfid = rfid;
    cmds->led = led;
    cmds->desc = desc;
    cmds->reply = reply;
    cmds->reply_ctx = reply_ctx;
    cmds->robot_type = RM_ADDR_BROADCAST;
    cmds->robot_id = RM_ADDR_BROADCAST;
    cmds->local_type = 4u;
    cmds->local_id = 0u;
}

bool fi_cmd_address_matches(const fi_commands_t *cmds,
                            const fi_cmd_frame_t *frame)
{
    uint8_t rid = frame->receiver_id;

    if ((frame->receiver_type != RM_ADDR_BROADCAST) &&
        (frame->receiver_type != cmds->local_type)) {
        return false;
    }
    if ((rid == RM_ADDR_BROADCAST) || (rid == cmds->local_id)) {
        return true;
    }
    /* Reference accepts the local id, the 0xE0 group address and the 0x1F
     * wildcard form; a mixed address such as 0xE1 is not a group match. */
    return (rid == cmds->local_id) || (rid == RM_ADDR_GROUP) ||
           (rid == RM_ADDR_ID_WILDCARD);
}

rm_err_t fi_commands_handle(fi_commands_t *cmds, const fi_cmd_frame_t *frame)
{
    size_t i;

    if ((cmds == NULL) || (frame == NULL)) {
        return RM_ERR_PARAM;
    }
    if ((frame->payload == NULL) && (frame->payload_len != 0u)) {
        return RM_ERR_PARAM;
    }
    if (!fi_cmd_address_matches(cmds, frame)) {
        /* Not addressed to this module: silently ignore, no reply. */
        return RM_OK;
    }

    for (i = 0u; i < RM_ARRAY_SIZE(k_cmd_table); ++i) {
        const fi_cmd_entry_t *entry = &k_cmd_table[i];
        if (entry->cmd != frame->cmd) {
            continue;
        }
        if ((frame->payload_len < entry->min_len) ||
            (frame->payload_len > entry->max_len)) {
            return RM_ERR_LEN;
        }
        return entry->handler(cmds, frame);
    }
    return RM_ERR_NOT_FOUND;
}
