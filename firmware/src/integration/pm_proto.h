#ifndef RM_INTEGRATION_PM_PROTO_H
#define RM_INTEGRATION_PM_PROTO_H

#include <stddef.h>

#include "pm/pm_commands.h"
#include "rm/proto/dispatch.h"
#include "rm/proto/frame.h"

#ifdef __cplusplus
extern "C" {
#endif

void pm_proto_bind(pm_cmd_ctx_t *ctx);
const rm_cmd_entry_t *pm_proto_table(size_t *count);
void *pm_proto_ctx(void);

#define PM_PROTO_LOCAL_TYPE 0x0Fu
#define PM_PROTO_LOCAL_ID 0u

typedef struct pm_proto_uplink {
    rm_err_t (*route)(const uint8_t *wire, size_t len);
    struct pm_diag_pending {
        uint8_t wire[18]; /* one-byte diagnostic status */
        uint8_t remaining;
        rm_addr_t peer;
        uint16_t cmd;
        uint16_t seq;
        uint32_t last_ms;
    } diag[8];
    uint16_t next_seq;
    uint16_t status_seq;
    uint32_t status_sent_ms;
    size_t status_len;
    rm_addr_t status_peer;
    uint8_t status_wire[20u]; /* B frame with three status bytes */
} pm_proto_uplink_t;

rm_err_t pm_proto_send_uplink(pm_proto_uplink_t *uplink, const pm_hal_t *hal,
                              const pm_cmd_state_t *state, rm_addr_t receiver,
                              uint16_t cmd, const uint8_t *payload, size_t len);
void pm_proto_handle_ack(pm_proto_uplink_t *uplink, const rm_frame_t *frame);
rm_err_t pm_proto_poll_uplink(pm_proto_uplink_t *uplink, const pm_hal_t *hal);

#ifdef __cplusplus
}
#endif

#endif /* RM_INTEGRATION_PM_PROTO_H */
