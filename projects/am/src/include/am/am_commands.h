#ifndef AM_COMMANDS_H
#define AM_COMMANDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "am/am_attack.h"
#include "am/am_hal.h"
#include "am/am_led.h"
#include "am/am_params.h"
#include "am/am_telemetry.h"
#include "rm/proto/frame.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * AM command dispatch (31 commands, reports/AM_report.md 7.1).
 *
 * The table below is the complete AM command set registered by the original
 * firmware at 0x0800C0D4.  IDs 0x81 and 0x85 share one handler, which keeps
 * the total at 31 entries.  Each entry carries the payload length window that
 * the decompiled handler actually reads; dispatch rejects anything outside
 * [min_len, max_len] before the handler runs.
 *
 * Protocol error codes follow the common AM/PM convention:
 *   0x0F message pool empty      0x17 CRC failure
 *   0x10 frame length invalid    0x1C no matching receiver/object
 *   0x19 invalid parameter       0x1D no command handler
 *   0x1E invalid payload length
 * Only the paths used by this module are generated: unknown IDs return
 * RM_ERR_NOT_FOUND + 0x1D, length violations RM_ERR_LEN + 0x1E, invalid
 * payload values RM_ERR_PARAM + 0x19, and I/O failures map to 0x10.
 *
 * Responses and events are injected as callbacks. The board app owns
 * wire framing and transport. Handlers call system_reset (if provided)
 * after persisting parameters.
 */

#define AM_CMD_COUNT 31u

#define AM_PROTO_ERR_NONE 0x00u
#define AM_PROTO_ERR_NOMEM 0x0Fu
#define AM_PROTO_ERR_FRAME_LEN 0x10u
#define AM_PROTO_ERR_CRC 0x17u
#define AM_PROTO_ERR_NO_OBJECT 0x1Cu
#define AM_PROTO_ERR_PARAM 0x19u
#define AM_PROTO_ERR_NO_HANDLER 0x1Du
#define AM_PROTO_ERR_BAD_LEN 0x1Eu

typedef struct am_cmd_frame {
    uint16_t cmd;
    const uint8_t *payload;
    uint16_t len;
    uint8_t robot_type;
    uint8_t robot_id;
    uint8_t receiver_type;
    uint8_t receiver_id;
    uint8_t sender_type;
    uint8_t sender_id;
    uint16_t seq;
    uint8_t flags;
    rm_frame_kind_t kind;
} am_cmd_frame_t;

typedef struct am_commands_ctx {
    const am_hal_t *hal;
    am_params_t *params;
    am_attack_t *attack;
    am_led_t *led;
    am_telemetry_t *telemetry; /* 0x1101 delayed/error queue, may be NULL */
    const uint16_t *adc_means; /* latest four channel means for 0x2F */

    const uint8_t *uid; /* 12-byte device UID, may be NULL */

    rm_err_t (*send_response)(void *user, uint16_t cmd, const uint8_t *data,
                              size_t len);
    rm_err_t (*send_event)(void *user, uint16_t cmd, const uint8_t *data,
                           size_t len);
    void (*system_reset)(void *user);
    /* Reference 0x1103 posts the 4-byte payload to the task mailbox at
     * 0x20000014.  A bare-metal port has no RTX task mailbox; the board may
     * install a queue/event hook here. */
    void (*mailbox_post)(void *user, uint32_t value);
    void *user;

    uint32_t mailbox;      /* 0x1103 value latch                        */
    uint8_t reinit_request; /* 0x100E value latch                       */
    bool addressing_active; /* 0x1005 0xFF auto-addressing loop         */
    uint8_t addressing_steps;
    bool raw250_pending;    /* raw 0x250 received during addressing     */

    /* Last accepted request, used to address the reply. */
    uint8_t reply_receiver_type;
    uint8_t reply_receiver_id;
    bool threshold_received;
    bool report_configured;
    uint8_t report_receiver;
    rm_frame_kind_t request_kind;
} am_commands_ctx_t;

typedef struct am_cmd_entry {
    uint16_t cmd;
    uint16_t min_len;
    uint16_t max_len;
    rm_err_t (*handler)(am_commands_ctx_t *ctx, const am_cmd_frame_t *frame);
} am_cmd_entry_t;

extern const am_cmd_entry_t am_cmd_table[AM_CMD_COUNT];

/* Dispatch one decoded command.  On success *proto_err is 0.  On failure the
 * return value is a module-level rm_err_t and *proto_err is the protocol code
 * to report (0x1D unknown command, 0x1E bad length, 0x19 bad parameters). */
rm_err_t am_commands_dispatch(am_commands_ctx_t *ctx,
                              const am_cmd_frame_t *frame,
                              uint8_t *proto_err);

#ifdef __cplusplus
}
#endif

#endif /* AM_COMMANDS_H */
