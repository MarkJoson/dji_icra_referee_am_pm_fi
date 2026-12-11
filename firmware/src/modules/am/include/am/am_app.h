#ifndef AM_APP_H
#define AM_APP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "am/am_attack.h"
#include "am/am_commands.h"
#include "am/am_hal.h"
#include "am/am_led.h"
#include "am/am_params.h"
#include "am/am_selftest.h"
#include "am/am_telemetry.h"
#include "rm/proto/ctx.h"
#include "rm/proto/msgpool.h"
#include "rm/proto/rx.h"
#include "rm/proto/transport.h"
#include "rm/proto/tx.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AM_APP_MSG_ARENA 4096u

typedef struct am_app {
    const am_hal_t *hal;
    am_params_t params;
    am_attack_t attack;
    am_led_t led;
    am_telemetry_t telemetry;
    am_selftest_t selftest;
    uint8_t adc_selfsample_tries;
    bool adc_selfsample_done;
    am_commands_ctx_t commands;

    rm_msgpool_t pool;
    rm_proto_rx_t rx;
    rm_proto_tx_t tx;
    rm_proto_ctx_t proto;
#ifndef AM_EXTERNAL_TRANSPORT
    rm_mock_transport_t transport;
#endif
    /* Active transmit transport.  NULL until am_app_start(); the start path
     * installs the internal mock transport unless am_app_set_transport()
     * supplied a board transport first.  Host tests and the mock ARM target
     * therefore keep the original in-memory frame queue. */
    rm_transport_t *active_transport;
    uint8_t msg_arena[AM_APP_MSG_ARENA];
    uint16_t adc_buf[AM_ATTACK_CHANNELS * AM_ATTACK_SAMPLES];
    uint16_t adc_means[AM_ATTACK_CHANNELS]; /* latest 0x2F source */
    uint8_t led_buf[0x103];  /* one 0x100B/C/D payload in flight */
    uint8_t led_burst_index; /* 0..23: 4 channels x (start+4 data+end) */
    bool led_burst_pending;
    bool uid_gate;           /* set by a raw 0x240+group hit event */
    uint32_t uid_last_ms;
    uint32_t heartbeat_last_ms; /* 500 ms 0x1500 status cadence */
    uint32_t report_1014_last_ms;
    uint32_t report_1019_last_ms;
    uint32_t raw_150_ms; /* reference 30/100 ms bus-activity timestamp */
    bool raw_150_seen;
    bool addressing_started;
    bool addressing_complete_pending;
    bool addressing_final_added;
    bool addressing_saved;
    uint8_t addressing_notify_stage; /* 0 idle, 1 raw 0x250, 2 raw 0x150 */
    uint32_t addressing_notify_start_ms;
    uint32_t addressing_notify_done_ms;
    bool addressing_notify_done_valid;
    uint32_t addressing_start_ms;
    uint8_t device_uid[12];
    uint8_t event_count;
    struct am_retry {
        uint32_t sent_ms;
        uint16_t cmd, seq, len;
        uint8_t peer_type, peer_id, remaining;
        uint8_t wire[273]; /* B header, 256-byte stats, CRC */
    } retries[2];
    uint16_t tx_seq;
    rm_err_t last_tx_error;
    rm_err_t last_cmd_error;
    bool initialized;
} am_app_t;

void am_app_init(am_app_t *app, const am_hal_t *hal);

/* Inject the wire-frame transport used for protocol replies/telemetry.
 * Call before am_app_start(); passing NULL restores the internal mock
 * transport, which remains the default for the host tests and the mock ARM
 * target.  The transport must outlive the application. */
void am_app_set_transport(am_app_t *app, rm_transport_t *transport);
/* Drop a partial RX frame (CAN source switch or receive timeout). */
void am_app_reset_rx(am_app_t *app);

/* Raw 0x240+group armor event: gates the periodic raw UID report. */
void am_app_note_uid_gate(am_app_t *app);

/* Raw 0x350 payload: deliver one word to the 0x1103 mailbox consumer. */
void am_app_post_mailbox(am_app_t *app, uint32_t value);

/* Raw 0x250/0x150 business flags (reference RX0 side effects). */
void am_app_note_250(am_app_t *app);
void am_app_note_150(am_app_t *app);
/* Rebuild the protocol context after a runtime group/address change. */
void am_app_rebind_address(am_app_t *app);

/* CAN SCE: reference updates armor channel 1 state and emits 0x150. */
void am_app_handle_can_sce(am_app_t *app);

rm_err_t am_app_start(am_app_t *app);
rm_err_t am_app_poll(am_app_t *app, uint32_t now_ms);
rm_err_t am_app_feed(am_app_t *app, const uint8_t *data, size_t len);
rm_err_t am_app_on_samples(am_app_t *app, const uint16_t *samples,
                           size_t samples_per_ch, bool half);
rm_err_t am_app_dispatch(am_app_t *app, uint16_t cmd, const uint8_t *payload,
                         size_t len);

#ifdef __cplusplus
}
#endif

#endif /* AM_APP_H */
