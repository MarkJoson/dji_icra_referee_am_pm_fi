#ifndef FI_COMMANDS_H
#define FI_COMMANDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fi/fi_descriptor.h"
#include "fi/fi_hal.h"
#include "fi/fi_led.h"
#include "fi/fi_rfid.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FI_CMD_SET_ADDRESS 0x0004u
#define FI_CMD_SET_LED_MODE 0x0005u
#define FI_CMD_LED_DIRECT 0x002Bu
#define FI_CMD_WRITE_DESC 0x0031u
#define FI_CMD_READ_DESC 0x0032u
#define FI_CMD_DEVICE_INFO 0x0080u
#define FI_CMD_RESET 0x0085u
#define FI_CMD_MODE 0x1500u
#define FI_CMD_WRITE_UID 0x1605u
#define FI_CMD_WRITE_MODE 0x1606u

/* Reply sink; the transport layer turns this into a B frame. */
typedef rm_err_t (*fi_cmd_reply_fn)(void *ctx, uint16_t cmd, uint8_t flags,
                                    const uint8_t *payload, size_t len);

/* Decoded B-frame fields needed by the FI handlers (payload starts at +0xF). */
typedef struct {
    uint16_t cmd;
    uint8_t flags;
    uint8_t robot_type;
    uint8_t robot_id;
    uint8_t receiver_type;
    uint8_t receiver_id;
    uint8_t sender_type;
    uint8_t sender_id;
    uint16_t seq;
    const uint8_t *payload;
    size_t payload_len;
} fi_cmd_frame_t;

typedef struct {
    const fi_hal_t *hal;
    fi_rfid_t *rfid;
    fi_led_t *led;
    fi_descriptor_t *desc;

    fi_cmd_reply_fn reply;
    void *reply_ctx;

    /* Two local address groups: robot (+4/+5) and receiver (+6/+7). */
    uint8_t robot_type;
    uint8_t robot_id;
    uint8_t local_type;
    uint8_t local_id;

    uint8_t write_uid[FI_RFID_UID_LEN];
    bool write_pending; /* descriptor +5 */
    bool read_pending;  /* descriptor +6 */
    bool reset_requested;
} fi_commands_t;

void fi_commands_init(fi_commands_t *cmds, const fi_hal_t *hal,
                      fi_rfid_t *rfid, fi_led_t *led, fi_descriptor_t *desc,
                      fi_cmd_reply_fn reply, void *reply_ctx);

/* Validates command id and payload length, then dispatches.  On a length or
 * field error no state is modified. */
bool fi_cmd_address_matches(const fi_commands_t *cmds,
                            const fi_cmd_frame_t *frame);
rm_err_t fi_commands_handle(fi_commands_t *cmds, const fi_cmd_frame_t *frame);

#ifdef __cplusplus
}
#endif

#endif /* FI_COMMANDS_H */
