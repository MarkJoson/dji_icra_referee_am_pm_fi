#ifndef FI_APP_H
#define FI_APP_H

#include <stdbool.h>
#include <stdint.h>

#include "fi/fi_commands.h"
#include "fi/fi_descriptor.h"
#include "fi/fi_hal.h"
#include "fi/fi_led.h"
#include "fi/fi_report.h"
#include "fi/fi_rfid.h"
#include "fi/fi_scheduler.h"
#include "fi/fi_uid_queue.h"
#include "rm/proto/frame.h"
#include "rm/proto/wire.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Reply/telemetry sink owned by the common protocol integration. */
typedef rm_err_t (*fi_app_send_fn)(void *ctx, uint16_t cmd, uint8_t flags,
                                   const uint8_t *payload, size_t len);
typedef rm_err_t (*fi_app_ack_fn)(void *ctx, const rm_frame_t *request);

#ifndef FI_APP_CAN_SOURCES
#define FI_APP_CAN_SOURCES 2u
#endif

/* An incomplete source older than this is recycled when a new CAN ID needs
 * a slot.  50 ms covers a maximum fragmented frame plus scheduling slack. */
#define FI_APP_CAN_SOURCE_TIMEOUT_MS 50u

typedef struct fi_app_can_source {
    uint32_t can_id;
    uint8_t buf[RM_PROTO_MAX_WIRE_LEN];
    size_t len;
    uint32_t last_use;
    uint32_t last_rx_ms;
    bool used;
} fi_app_can_source_t;

typedef struct fi_app {
    const fi_hal_t *hal;
    fi_descriptor_t desc;
    fi_led_t led;
    fi_rfid_t rfid;
    fi_rfid_default_ops_t chip_ops;
    fi_uid_queue_t uidq;
    fi_reporter_t reporter;
    fi_commands_t commands;
    fi_scheduler_t scheduler;
    fi_app_send_fn send;
    fi_app_ack_fn send_ack;
    void *send_ctx;
    uint8_t write_attempts;
    uint8_t card_cursor; /* rotating first slot for fair dual-card service */
    rm_err_t write_status;
    uint8_t device_uid[FI_DESC_UID_LEN];
    fi_app_can_source_t can_src[FI_APP_CAN_SOURCES];
    uint32_t can_use_seq;
    uint32_t reply_can_id;
    uint8_t reply_type;
    uint8_t reply_id;
    bool initialized;
    bool rfid_ready;
} fi_app_t;

void fi_app_init(fi_app_t *app, const fi_hal_t *hal);
void fi_app_set_send(fi_app_t *app, fi_app_send_fn send, void *ctx);

/* Loads the descriptor, initialises domain objects, registers the 10/100/500 ms
 * work items, and tries the RFID chip init (failure is non-fatal). */
rm_err_t fi_app_start(fi_app_t *app);

/* Main-loop poll: runs due work items and the soft-timer hook. */
rm_err_t fi_app_poll(fi_app_t *app, uint32_t now_ms);

/* One card-table scan (the 10 ms work body): reads up to four inventoried
 * records, programs them in 0x1605 write mode, or queues valid records for
 * the 0x1600 report.  Exposed for the record-transaction tests. */
void fi_app_card_tick(fi_app_t *app);

/* Handle one decoded B frame through the FI command table. */
rm_err_t fi_app_handle_frame(fi_app_t *app, const fi_cmd_frame_t *frame);

/* Feed one classic CAN payload chunk (<=8 bytes).  The app reassembles the
 * 0x5A byte stream and dispatches complete A/B frames; any CAN ID is accepted
 * (the original filter/routing layer selects sources before this point). */
rm_err_t fi_app_handle_can(fi_app_t *app, uint32_t can_id,
                           const uint8_t *data, uint8_t len);

#ifdef __cplusplus
}
#endif

#endif /* FI_APP_H */
