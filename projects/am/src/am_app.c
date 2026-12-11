#include "am/am_app.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "am_proto.h"
#include "rm/core/endian.h"
#include "rm/proto/frame.h"
#include "rm/proto/protocol_constants.h"
#include "rm/proto/router.h"

/* Fixed header words of the reference LED-burst start/end frames: a u16 at
 * offset 0 and a u32 at offset 8.  The golden code copies them verbatim; the
 * original meaning is opaque, so they are keyed by their buffer offset. */
#define AM_LED_FRAME_HDR_W0 0x0400u
#define AM_LED_FRAME_HDR_W8 0x02000700u

/* The reconstructed detector has no vendor classifier; the reference sends
 * this "unclassified" result code on that branch (0800643e..08006468). */
#define AM_ATTACK_CLASS_UNCLASSIFIED 0x33u

static rm_err_t app_send_frame(am_app_t *app, uint16_t cmd,
                               const uint8_t *payload, size_t len,
                               uint8_t receiver_type, uint8_t receiver_id,
                               uint16_t seq, rm_frame_kind_t kind)
{
    rm_frame_t frame;
    uint8_t wire[RM_PROTO_MAX_WIRE_LEN];
    size_t out_len = 0u;
    rm_proto_err_t rc;

    if (len > RM_PROTO_MAX_PAYLOAD) {
        app->last_tx_error = RM_ERR_LEN;
        return RM_ERR_LEN;
    }
    memset(&frame, 0, sizeof(frame));
    frame.kind = kind;
    frame.len_flags = (kind == RM_FRAME_KIND_B) ? 1u : 0u;
    frame.robot.type = app->params.record.robot_type;
    frame.robot.id = app->params.record.robot_id;
    frame.receiver.type = receiver_type;
    frame.receiver.id = receiver_id;
    frame.sender.type = RM_ADDR_TYPE_ARMOR;
    frame.sender.id = app->params.record.group;
    frame.cmd = cmd;
    struct am_retry *retry = NULL;
    if (cmd == AM_CMD_STATS ||
        (cmd == AM_CMD_ATTACK_REPORT && app->commands.report_configured)) {
        /* The attack report body is XTEA-encrypted (flag bit 1); the stats
         * request only asks for an ACK. */
        frame.flags = RM_FRAME_ACK_REQ | (cmd == AM_CMD_ATTACK_REPORT
                                              ? RM_FRAME_FLAG_XTEA
                                              : 0u);
        for (size_t i = 0; i < 2u; ++i) {
            if (!app->retries[i].remaining) {
                retry = &app->retries[i];
                break;
            }
        }
        if (!retry) {
            return RM_ERR_BUSY;
        }
    }
    frame.seq = seq;
    frame.payload_len = (uint16_t)len;
    if (len != 0u) {
        memcpy(frame.payload, payload, len);
    }
    if (kind == RM_FRAME_KIND_B) {
        rc = rm_frame_pack_b(&rm_wire_am, &frame, wire, sizeof(wire), &out_len);
    } else {
        rc = rm_frame_pack_a(&rm_wire_am, &frame, wire, sizeof(wire), &out_len);
    }
    if (rc != RM_PROTO_OK && !(rc == RM_PROTO_ERR_CRYPTO && out_len != 0)) {
        app->last_tx_error = RM_ERR_STATE;
        return RM_ERR_STATE;
    }
    if (app->active_transport == NULL) {
        app->last_tx_error = RM_ERR_STATE;
        return RM_ERR_STATE;
    }
    if (retry != NULL && out_len > sizeof(retry->wire)) {
        return RM_ERR_LEN;
    }
    {
        rm_err_t send_rc =
            rm_transport_send(app->active_transport, wire, out_len);

        if (send_rc != RM_OK) {
            /* Preserve OVERFLOW so the LED burst can retry the same frame
             * when the fragment ring drains. */
            app->last_tx_error = send_rc;
            return send_rc;
        }
    }
    if (retry != NULL) {
        memcpy(retry->wire, wire, out_len);
        retry->seq = seq;
        retry->cmd = cmd;
        retry->len = (uint16_t)out_len;
        retry->peer_type = receiver_type;
        retry->peer_id = receiver_id;
        retry->remaining = 9u;
        retry->sent_ms = am_hal_now_ms(app->hal);
    }
    return RM_OK;
}

static rm_err_t app_send_response(void *user, uint16_t cmd,
                                  const uint8_t *data, size_t len)
{
    am_app_t *app = (am_app_t *)user;
    rm_frame_kind_t kind = RM_FRAME_KIND_A;

    /* These handlers share the original request-version reply routine. */
    if ((cmd == AM_CMD_UID) || (cmd == AM_CMD_SCALED) || (cmd == AM_CMD_RAW) ||
        (cmd == AM_CMD_FORWARD) || (cmd == AM_CMD_THRESHOLDS) ||
        (cmd == AM_CMD_REPORT) || (cmd == AM_CMD_LED_REPORT)) {
        kind = app->commands.request_kind;
    }
    if (cmd == AM_CMD_ADC) {
        return app_send_frame(app, cmd, data, len, 1u, 0u, ++app->tx_seq, kind);
    }
    if (cmd == AM_CMD_STATS) {
        kind = RM_FRAME_KIND_B;
    }
    return app_send_frame(app, cmd, data, len,
                          app->commands.reply_receiver_type,
                          app->commands.reply_receiver_id, ++app->tx_seq,
                          kind);
}

static rm_err_t app_send_event(void *user, uint16_t cmd, const uint8_t *data,
                               size_t len)
{
    am_app_t *app = (am_app_t *)user;

    return app_send_frame(app, cmd, data, len, 0xFFu, 0xFFu, ++app->tx_seq,
                          RM_FRAME_KIND_A);
}

static void app_system_reset(void *user)
{
    am_app_t *app = (am_app_t *)user;
    if ((app->hal != NULL) && (app->hal->system_reset != NULL)) {
        app->hal->system_reset(app->hal->ctx);
    }
}

/* AM_PROTO_ERR_FRAME_LEN (0x10) and RM_PROTO_ERR_NO_HANDLER (0x10) share
 * their numeric value, so the error byte alone cannot tell a full TX queue
 * from an unknown command.  Classify against the command table instead. */
static rm_err_t app_frame_error(const rm_frame_t *frame, rm_proto_err_t rc)
{
    size_t count = 0u;
    const rm_cmd_entry_t *table;
    const rm_cmd_entry_t *entry;

    if (frame == NULL) {
        return RM_ERR_IO;
    }
    table = am_proto_table(&count);
    entry = rm_dispatch_find(table, count, frame->cmd);
    if (entry == NULL) {
        return RM_ERR_NOT_FOUND;
    }
    if ((frame->payload_len < entry->min_len) ||
        (frame->payload_len > entry->max_len)) {
        return RM_ERR_LEN;
    }
    switch (rc) {
    case 0x1Du: /* AM_PROTO_ERR_NO_HANDLER */
        return RM_ERR_NOT_FOUND;
    case 0x1Eu: /* AM_PROTO_ERR_BAD_LEN */
        return RM_ERR_LEN;
    case 0x19u: /* AM_PROTO_ERR_PARAM */
        return RM_ERR_PARAM;
    default:
        /* AM_PROTO_ERR_FRAME_LEN and reply-queue failures. */
        return RM_ERR_IO;
    }
}

static void app_rx_cb(void *ctx, const rm_frame_t *frame)
{
    am_app_t *app = (am_app_t *)ctx;
    rm_proto_err_t rc;

    if (frame->kind == RM_FRAME_KIND_B && frame->flags == RM_FRAME_ACK_RESP &&
        rm_router_accept_frame(&app->proto.local, frame) &&
        frame->payload_len == RM_FRAME_ACK_PAYLOAD_LEN) {
        for (size_t i = 0; i < 2u; ++i) {
            struct am_retry *r = &app->retries[i];
            if (r->cmd == frame->cmd && r->seq == rm_get_le16(frame->payload) &&
                r->peer_type == frame->sender.type && r->peer_id == frame->sender.id) {
                r->remaining = 0u;
            }
        }
        return;
    }
    if (rm_frame_ack_requested(frame) &&
        rm_router_accept_frame(&app->proto.local, frame)) {
        uint8_t ack[RM_FRAME_ACK_WIRE_LEN];
        rm_addr_t robot = {app->params.record.robot_type,
                           app->params.record.robot_id};
        rm_addr_t sender = {app->proto.local.type, app->proto.local.id};
        size_t len = rm_frame_pack_ack(&rm_wire_am, frame, robot, sender, ack);
        rm_err_t send_rc = rm_transport_send(app->active_transport, ack, len);

        if (send_rc != RM_OK) {
            app->last_tx_error = send_rc;
        }
    }
    rc = rm_proto_ctx_handle(&app->proto, frame, &app->commands);

    if (rc == RM_PROTO_OK || rc == RM_PROTO_ERR_ADDR_FILTER) {
        return;
    }
    app->last_cmd_error = app_frame_error(frame, rc);
}

static rm_err_t app_telemetry_tx(void *user, uint16_t cmd,
                                 const uint8_t *data, size_t len)
{
    am_app_t *app = (am_app_t *)user;
    uint8_t receiver_type = 0xFFu;
    uint8_t receiver_id = 0xFFu;

    /* Reference destinations: LED frames 0x83/0, 0x1101 0x80/0,
     * startup 0x1102 1/0 and the 0x2C error log 0x82/0. */
    if ((cmd == AM_CAN_ID_LED_FRAME_START) ||
        (cmd == AM_CAN_ID_LED_FRAME_DATA) ||
        (cmd == AM_CAN_ID_LED_FRAME_END)) {
        receiver_type = AM_RX_TYPE_LED_FRAME;
        receiver_id = 0u;
    } else if (cmd == AM_CAN_ID_ERROR_REPORT) {
        receiver_type = AM_RX_TYPE_ERROR_REPORT;
        receiver_id = 0u;
    } else if (cmd == AM_CAN_ID_LED_ERROR) {
        receiver_type = 1u;
        receiver_id = 0u;
    } else if (cmd == AM_CAN_ID_ERROR_LOG) {
        receiver_type = AM_RX_TYPE_ERROR_LOG;
        receiver_id = 0u;
    }
    return app_send_frame(app, cmd, data, len, receiver_type, receiver_id,
                          ++app->tx_seq,
                          receiver_type == AM_RX_TYPE_LED_FRAME
                              ? RM_FRAME_KIND_B
                              : RM_FRAME_KIND_A);
}

static void app_report_dma(am_app_t *app, const uint16_t *samples, size_t count)
{
    uint16_t means[AM_ATTACK_CHANNELS];
    unsigned ch;

    if ((app->telemetry.hal == NULL) || (count == 0u)) {
        return;
    }
    for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
        const uint16_t *src = &samples[(size_t)ch * count];
        uint32_t sum = 0u;
        size_t i;

        for (i = 0u; i < count; ++i) {
            sum += src[i];
        }
        means[ch] = (uint16_t)(sum / count);
    }
    {
        float delta = NAN;

        if (app->attack.baseline_valid) {
            delta = 0.0f;
            for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
                float scale = am_params_channel_scale(&app->params,
                                                      (uint8_t)ch);
                float base = (float)app->attack.channel[ch].baseline;

                delta += ((float)means[ch] - base) * scale;
            }
        }
        memcpy(app->adc_means, means, sizeof(app->adc_means));
        (void)am_telemetry_on_dma(&app->telemetry,
                                  am_hal_now_ms(app->hal), means, delta);
    }
}

/* Reference taskinit samples 4 x 512 channels and validates a plausible
 * front end before the attack task starts.  The first completed DMA window
 * serves as that sample; a failed check keeps attack processing disabled
 * and retries on the next window instead of latching a cold-start fault. */
static bool app_selfsample_ok(am_app_t *app, const uint16_t *samples,
                              size_t samples_per_ch)
{
    uint16_t means[AM_ATTACK_CHANNELS];

    if (app->adc_selfsample_done) {
        return true;
    }
    if (am_selftest_adc_selfsample(samples, samples_per_ch, means) == RM_OK) {
        app->adc_selfsample_done = true;
        (void)am_telemetry_report_startup(&app->telemetry, 1u);
        return true;
    }
    if (app->adc_selfsample_tries != UINT8_MAX) {
        ++app->adc_selfsample_tries;
    }
    return false;
}

/* Original DMA window: 4 channels x 512 samples, channel-major.  The half
 * interrupt covers channels 0..1 and the full interrupt channels 2..3. */
static void app_adc_half(void *user)
{
    am_app_t *app = (am_app_t *)user;

    /* Only the full callback has all four channel buffers from the same
     * window; the half callback must not satisfy the self-sample with stale
     * channels 2/3.  It simply waits until the full check has passed. */
    if (!app->adc_selfsample_done) {
        return;
    }
    (void)am_attack_on_channel_block(&app->attack, app->adc_buf,
                                     AM_ATTACK_SAMPLES, 0u, 2u);
    /* Telemetry is emitted only when all four channels belong to the same
     * completed batch (full callback). */
}

static void app_adc_full(void *user)
{
    am_app_t *app = (am_app_t *)user;
    const uint16_t *second = &app->adc_buf[2u * AM_ATTACK_SAMPLES];
    bool ready = app_selfsample_ok(app, app->adc_buf, AM_ATTACK_SAMPLES);

    if (ready) {
        (void)am_attack_on_channel_block(&app->attack, second,
                                         AM_ATTACK_SAMPLES, 2u, 2u);
    }
    app_report_dma(app, app->adc_buf, AM_ATTACK_SAMPLES);
}

/* One frame of the reference LED burst: four channels, each with a 12-byte
 * start, four 0x103-byte delta chunks and a 12-byte end.  The sender is
 * driven from the poll loop so the CAN fragment queue can drain between
 * frames instead of rejecting a whole burst. */
/* Reference 0800B72C: armor descriptor slot 0/2 states map to the LED code
 * sent in the one-byte 0x1500 status every 500 ticks. */
static uint8_t app_robot_type_led_code(const am_app_t *app)
{
    const uint8_t *state = app->params.record.armor_state;

    if (state[0] == 4u) {
        return 0x50u;
    }
    if (state[0] == 7u) {
        return 0x51u;
    }
    if (state[2] == 0u) {
        if (state[0] == 5u) {
            return 0x53u;
        }
        if (state[0] == 6u) {
            return 0x54u;
        }
    } else {
        return 0x52u;
    }
    return 0u;
}

static void app_led_burst_step(am_app_t *app)
{
    uint8_t ch;
    uint8_t part;
    uint8_t *buf = app->led_buf;
    rm_err_t rc;

    if (!app->led_burst_pending || (app->led_burst_index >= 24u)) {
        app->led_burst_pending = false;
        return;
    }
    ch = (uint8_t)(app->led_burst_index / 6u);
    part = (uint8_t)(app->led_burst_index % 6u);
    if ((part == 0u) || (part == 5u)) {
        memset(buf, 0, 12u);
        rm_put_le16(&buf[0], AM_LED_FRAME_HDR_W0);
        buf[2] = ch;
        buf[3] = 0u;
        rm_put_le_f32(&buf[4], am_params_channel_scale(&app->params, ch));
        rm_put_le32(&buf[8], AM_LED_FRAME_HDR_W8);
        rc = am_telemetry_send_led_frame(
            &app->telemetry,
            (part == 0u) ? AM_CAN_ID_LED_FRAME_START
                         : AM_CAN_ID_LED_FRAME_END,
            buf, 12u);
    } else {
        size_t off = (size_t)(part - 1u) * 128u;
        size_t i;
        const am_attack_channel_t *cs =
            am_attack_channel_state(&app->attack, ch);
        uint16_t baseline = (cs != NULL) ? cs->baseline : 0u;

        memset(buf, 0, AM_LED_FRAME_DATA_SIZE);
        buf[0] = ch;
        rm_put_le16(&buf[1], (uint16_t)(off * 2u));
        for (i = 0u; (i < 128u) && ((off + i) < AM_ATTACK_SAMPLES); ++i) {
            int16_t delta = (int16_t)((int32_t)baseline -
                                      (int32_t)app->adc_buf[
                                          ((size_t)ch * AM_ATTACK_SAMPLES) +
                                          off + i]);
            rm_put_le16(&buf[3u + (i * 2u)], (uint16_t)delta);
        }
        rc = am_telemetry_send_led_frame(&app->telemetry,
                                         AM_CAN_ID_LED_FRAME_DATA, buf,
                                         AM_LED_FRAME_DATA_SIZE);
    }
    if (rc == RM_ERR_OVERFLOW) {
        return; /* transport full: retry this frame on the next poll */
    }
    ++app->led_burst_index;
    if (app->led_burst_index >= 24u) {
        app->led_burst_pending = false;
    }
}

static void app_attack_event(void *user, uint16_t can_id, const uint8_t *data,
                             uint8_t len)
{
    am_app_t *app = (am_app_t *)user;
    if ((can_id == AM_CAN_ID_ATTACK) && (data != NULL) && (len >= 2u) &&
        (data[1] == 2u)) {
        if (data[0] < AM_ATTACK_CHANNELS && app->commands.report_configured) {
            uint8_t report[12] = {0};
            float amplitude = 0.0f;
            for (size_t ch = 0; ch < AM_ATTACK_CHANNELS; ++ch) {
                amplitude += app->attack.channel[ch].mean_abs;
            }
            rm_put_le_f32(report, amplitude * 0.25f);
            /* The reconstructed detector supplies no vendor classifier result.
             * Use the reference unclassified branch (0800643e..08006468). */
            report[8] = AM_ATTACK_CLASS_UNCLASSIFIED;
            report[9] = (app->commands.reinit_request >> 3) & 1u;
            report[10] = ++app->event_count;
            (void)app_send_frame(app, AM_CMD_ATTACK_REPORT, report,
                                 sizeof(report), app->commands.report_receiver,
                                 0u, ++app->tx_seq, RM_FRAME_KIND_B);
        }
        app->led_burst_pending = true;
        app->led_burst_index = 0u;
    }
    if ((app->hal != NULL) && (app->hal->can_send != NULL)) {
        /* Reference 0x150 is a zero-length raw event; the internal channel/
         * state bytes are not part of the wire frame. */
        if (can_id == AM_CAN_ID_ATTACK) {
            (void)am_telemetry_report_attack(&app->telemetry,
                                             (data != NULL) ? data[0] : 0u,
                                             (data != NULL) ? data[1] : 0u);
        } else {
            (void)app->hal->can_send(app->hal->ctx, can_id, data, len);
        }
    }
}

void am_app_init(am_app_t *app, const am_hal_t *hal)
{
    memset(app, 0, sizeof(*app));
    app->hal = hal;
}

void am_app_set_transport(am_app_t *app, rm_transport_t *transport)
{
    if (app != NULL) {
        app->active_transport = transport;
    }
}

void am_app_reset_rx(am_app_t *app)
{
    if (app != NULL) {
        (void)rm_proto_rx_init(&app->rx, &rm_wire_am, app_rx_cb, app);
    }
}

void am_app_note_uid_gate(am_app_t *app)
{
    if ((app != NULL) && (!app->uid_gate)) {
        /* Repeated hit events must not restart the 500 ms cadence. */
        app->uid_gate = true;
        app->uid_last_ms = am_hal_now_ms(app->hal);
    }
}

void am_app_post_mailbox(am_app_t *app, uint32_t value)
{
    if (app != NULL) {
        app->commands.mailbox = value;
        if (app->commands.mailbox_post != NULL) {
            app->commands.mailbox_post(app->commands.user, value);
        }
    }
}

void am_app_note_250(am_app_t *app)
{
    if (app != NULL) {
        app->commands.raw250_pending = true;
    }
}

void am_app_note_150(am_app_t *app)
{
    if (app != NULL) {
        app->raw_150_ms = am_hal_now_ms(app->hal);
        app->raw_150_seen = true;
    }
}

void am_app_rebind_address(am_app_t *app)
{
    rm_local_addr_t local;
    const rm_cmd_entry_t *table;
    size_t table_count = 0u;

    if ((app == NULL) || (!app->initialized)) {
        return;
    }
    table = am_proto_table(&table_count);
    local.type = RM_ADDR_TYPE_ARMOR;
    local.id = app->params.record.group;
    (void)am_app_reset_rx(app);
    (void)rm_proto_ctx_init(&app->proto, &rm_wire_am, &local, &app->pool,
                            &app->rx, app->active_transport, table,
                            table_count);
}

void am_app_handle_can_sce(am_app_t *app)
{
    if ((app == NULL) || (!app->initialized)) {
        return;
    }
    /* Reference 080066A0 updates armor slot 1 only; it sends no frame. */
    am_params_set_armor_state(&app->params, 1u, 1u);
}

rm_err_t am_app_start(am_app_t *app)
{
    rm_local_addr_t local;
    size_t table_count = 0u;
    const rm_cmd_entry_t *table;
    rm_err_t rc;

    if ((app == NULL) || (app->hal == NULL)) {
        return RM_ERR_PARAM;
    }
    if (app->hal->uid_read != NULL) {
        (void)app->hal->uid_read(app->hal->ctx, app->device_uid);
    }
    rc = am_params_init(&app->params, app->hal, app->device_uid);
    if (rc != RM_OK) {
        return rc;
    }
    rc = am_attack_init(&app->attack, app->hal, &app->params);
    if (rc != RM_OK) {
        return rc;
    }
    am_attack_set_event_cb(&app->attack, app_attack_event, app);
    rc = am_led_init(&app->led, app->hal, &app->params);
    if (rc != RM_OK) {
        return rc;
    }
    rc = am_telemetry_init(&app->telemetry, app->hal, &app->params,
                           app_telemetry_tx, app, app->device_uid);
    if (rc != RM_OK) {
        return rc;
    }
    /* Boot hand-off integrity check (reference main before taskinit).  Its
     * result is observable in app->selftest; a failing read must not stop
     * the application, matching the reference's repair-and-continue path. */
    rc = am_selftest_init(&app->selftest, app->hal, &app->telemetry);
    if (rc != RM_OK) {
        return rc;
    }
    (void)am_selftest_boot_check(&app->selftest, app->device_uid, NULL);
    /* Reference calibration sequence: 0x151 state 0 before ADC DMA starts,
     * state 1 once the first 4x512 window validates. */
    (void)am_telemetry_report_startup(&app->telemetry, 0u);
    /* Start continuous sampling only after telemetry and the self-test are
     * ready: the DMA callback can fire immediately after this call. */
    if (app->hal->adc_dma_start != NULL) {
        rc = app->hal->adc_dma_start(app->hal->ctx, app->adc_buf,
                                     AM_ATTACK_SAMPLES, app_adc_half,
                                     app_adc_full, app);
        if (rc != RM_OK) {
            return rc;
        }
    }

    memset(&app->commands, 0, sizeof(app->commands));
    app->commands.hal = app->hal;
    app->commands.params = &app->params;
    app->commands.attack = &app->attack;
    app->commands.led = &app->led;
    app->commands.telemetry = &app->telemetry;
    app->commands.adc_means = app->adc_means;
    app->commands.uid = app->device_uid;
    app->commands.send_response = app_send_response;
    app->commands.send_event = app_send_event;
    app->commands.system_reset = app_system_reset;
    app->commands.user = app;

    am_proto_bind(&app->commands);
    table = am_proto_table(&table_count);

    (void)rm_msgpool_init(&app->pool, app->msg_arena, sizeof(app->msg_arena),
                          RM_MSG_HDR_SIZE_AM);
    (void)rm_proto_rx_init(&app->rx, &rm_wire_am, app_rx_cb, app);
    /* A board transport injected with am_app_set_transport() takes over;
     * otherwise keep the historical in-memory mock queue. */
    if (app->active_transport == NULL) {
#ifdef AM_EXTERNAL_TRANSPORT
        return RM_ERR_STATE;
#else
        rm_mock_transport_init(&app->transport);
        app->active_transport = &app->transport.base;
#endif
    }
    (void)rm_proto_tx_init(&app->tx, &rm_wire_am, &app->pool,
                           app->active_transport);

    local.type = RM_ADDR_TYPE_ARMOR;
    local.id = app->params.record.group;
    rc = (rm_err_t)rm_proto_ctx_init(&app->proto, &rm_wire_am, &local,
                                     &app->pool, &app->rx,
                                     app->active_transport, table, table_count);
    if (rc != RM_OK) {
        return rc;
    }
    /* taskinit sends three empty 0x1102 indications before the LED task.
     * The raw UID report is gated by a 0x240+group hit event and repeats
     * about every 500 ticks, so it starts later from the poll loop. */
    (void)am_telemetry_send_led_frame(&app->telemetry, AM_CAN_ID_LED_ERROR,
                                      NULL, 0u);
    (void)am_telemetry_send_led_frame(&app->telemetry, AM_CAN_ID_LED_ERROR,
                                      NULL, 0u);
    (void)am_telemetry_send_led_frame(&app->telemetry, AM_CAN_ID_LED_ERROR,
                                      NULL, 0u);
    app->initialized = true;
    return RM_OK;
}

rm_err_t am_app_poll(am_app_t *app, uint32_t now_ms)
{
    rm_err_t rc;

    if ((app == NULL) || (!app->initialized)) {
        return RM_ERR_STATE;
    }
    for (size_t i = 0; i < 2u; ++i) {
        struct am_retry *r = &app->retries[i];
        if (r->remaining && now_ms - r->sent_ms >= 500u &&
            rm_transport_send(app->active_transport, r->wire, r->len) == RM_OK) {
            --r->remaining;
            r->sent_ms = now_ms;
        }
    }
    rc = am_attack_tick(&app->attack, now_ms);
    if (rc != RM_OK) {
        return rc;
    }
    rc = am_led_tick(&app->led, now_ms);
    if (rc != RM_OK) {
        return rc;
    }
    app_led_burst_step(app);
    /* Reference 0800A140 0x1005=0xFF auto-addressing: while calibration is
     * not complete, each raw 0x250 advances the group; completion adds the
     * final step.  The board rebinds its filters when the group changes. */
    if (app->commands.addressing_active) {
        bool recent_150;

        if (!app->addressing_started) {
            /* Start a fresh calibration window instead of reusing the boot
             * self-sample result. */
            app->addressing_started = true;
            app->addressing_start_ms = now_ms;
            app->adc_selfsample_done = false;
            app->adc_selfsample_tries = 0u;
            app->addressing_complete_pending = false;
            app->addressing_final_added = false;
            app->addressing_saved = false;
            app->addressing_notify_stage = 0u;
            app->addressing_notify_done_ms = 0u;
            app->addressing_notify_done_valid = false;
        }
        recent_150 = app->raw_150_seen &&
                     ((int32_t)(now_ms - app->raw_150_ms) < 100);
        if (recent_150 && app->addressing_complete_pending &&
            (app->addressing_notify_stage == 0u)) {
            /* A late bus event withdraws a completion that has not yet been
             * committed to Flash. */
            if (app->addressing_final_added) {
                --app->params.record.group;
                app->addressing_final_added = false;
            }
            app->addressing_complete_pending = false;
        }
        if (!app->addressing_complete_pending) {
            /* Raw 0x250 is the step handshake; freeze it once completion is
             * pending so a save retry cannot commit a different group. */
            if ((!app->adc_selfsample_done) &&
                app->commands.raw250_pending &&
                (app->commands.addressing_steps < 32u)) {
                app->commands.raw250_pending = false;
                ++app->commands.addressing_steps;
                ++app->params.record.group;
            }
            if ((!recent_150) &&
                (app->adc_selfsample_done ||
                 ((int32_t)(now_ms - app->addressing_start_ms) >= 2000))) {
                app->addressing_complete_pending = true;
            }
        }
        if (app->addressing_complete_pending) {
            if (!app->addressing_final_added) {
                ++app->params.record.group;
                app->addressing_final_added = true;
            }
            if ((!app->addressing_saved) &&
                (am_params_save(&app->params) == RM_OK)) {
                app->addressing_saved = true;
            }
            if (app->addressing_saved &&
                (app->addressing_notify_stage == 0u)) {
                app->addressing_notify_stage = 1u;
                app->addressing_notify_start_ms = now_ms;
            }
        }
        if (app->addressing_notify_stage != 0u) {
            rm_err_t notify = RM_OK;
            uint8_t zero = 0u;

            /* Reference calibration success emits raw 0x250 then 0x150
             * before the address change; retry a BUSY mailbox instead of
             * resetting with the events unsent. */
            if (app->addressing_notify_stage == 1u) {
                if ((app->hal == NULL) || (app->hal->can_send == NULL)) {
                    notify = RM_ERR_UNSUPPORTED;
                } else {
                    notify = app->hal->can_send(app->hal->ctx,
                                                AM_CAN_ID_CALIB_NOTIFY, &zero,
                                                0u);
                }
                if (notify == RM_OK) {
                    app->addressing_notify_stage = 2u;
                }
            }
            if (app->addressing_notify_stage == 2u) {
                if ((app->hal == NULL) || (app->hal->can_send == NULL)) {
                    notify = RM_ERR_UNSUPPORTED;
                } else {
                    notify = app->hal->can_send(app->hal->ctx,
                                                AM_CAN_ID_ATTACK, &zero, 0u);
                }
                if (notify == RM_OK) {
                    app->addressing_notify_stage = 3u;
                }
            }
            if (app->addressing_notify_stage == 3u) {
                if (!app->addressing_notify_done_valid) {
                    /* Start the wait after both frames have actually been
                     * accepted, not at the poll entry before Flash writes.
                     * Fall back to the poll time when the HAL has no clock. */
                    app->addressing_notify_done_ms =
                        ((app->hal != NULL) && (app->hal->now_ms != NULL))
                            ? am_hal_now_ms(app->hal)
                            : now_ms;
                    app->addressing_notify_done_valid = true;
                }
                /* Reference calibrate waits 100 ticks after sending the two
                 * raw events before the address change/reset. */
                if ((int32_t)(now_ms -
                              app->addressing_notify_done_ms) >= 100) {
                    app->commands.addressing_active = false;
                    app->addressing_started = false;
                    app->addressing_complete_pending = false;
                    app->addressing_final_added = false;
                    app->addressing_saved = false;
                    app->addressing_notify_stage = 0u;
                    app->addressing_notify_done_ms = 0u;
                    app->addressing_notify_done_valid = false;
                    if (app->commands.system_reset != NULL) {
                        app->commands.system_reset(app->commands.user);
                    }
                }
            }
        }
    } else {
        app->addressing_started = false;
        app->addressing_complete_pending = false;
        app->addressing_final_added = false;
        app->addressing_saved = false;
        app->addressing_notify_stage = 0u;
        app->addressing_notify_done_ms = 0u;
        app->addressing_notify_done_valid = false;
    }
    bool periodic = (uint32_t)(now_ms - app->heartbeat_last_ms) >= 500u;
    if (periodic) {
        uint8_t code = app_robot_type_led_code(app);
        /* Reference taskinit loop: one-byte 0x1500 status every 500 ticks,
         * addressed to the manager (PM_MC_ADDR = {1, 0} on the PM). */
        rm_err_t hb = app_send_frame(app, AM_CMD_STATUS_HEARTBEAT, &code, 1u,
                                     1u, 0u, ++app->tx_seq, RM_FRAME_KIND_A);

        /* Reference taskinit loop: one-byte 0x1500 status every 500 ticks.
         * A full fragment ring retries the same period instead of skipping
         * the status entirely. */
        if (hb != RM_ERR_OVERFLOW) {
            app->heartbeat_last_ms = now_ms;
        }
    }
    if (app->uid_gate && (app->telemetry.uid_tx_stage == 0u) &&
        ((int32_t)(now_ms - app->uid_last_ms) >= 500)) {
        (void)am_telemetry_send_uid(&app->telemetry,
                                    app->params.record.group);
        app->uid_last_ms = now_ms;
    }
    /* Reference taskinit loop, after the UID: 0x1014 carries the 14-byte
     * ADC/attack block (four channel means at +6) while sampling is live. */
    if (app->adc_selfsample_done &&
        ((int32_t)(now_ms - app->report_1014_last_ms) >= 500)) {
        uint8_t data[AM_CMD_ADC_MEANS_LEN];
        uint8_t ch;
        rm_err_t send_rc;

        memset(data, 0, sizeof(data));
        for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
            rm_put_le16(&data[6u + (2u * ch)], app->adc_means[ch]);
        }
        send_rc = app_send_frame(app, AM_CMD_ADC_MEANS, data, sizeof(data), 1u,
                                 0u, ++app->tx_seq, RM_FRAME_KIND_B);
        if (send_rc != RM_ERR_OVERFLOW) {
            app->report_1014_last_ms = now_ms;
        }
    }
    /* 0x1019: empty one-second status report. */
    if (periodic && !app->commands.threshold_received &&
        (uint32_t)(now_ms - app->report_1019_last_ms) > 1000u) {
        rm_err_t send_rc = app_send_frame(app, AM_CMD_STATUS, NULL, 0u, 1u, 0u,
                                          ++app->tx_seq, RM_FRAME_KIND_B);

        if (send_rc != RM_ERR_OVERFLOW) {
            app->report_1019_last_ms = now_ms;
        }
    }
    rc = am_telemetry_tick(&app->telemetry, now_ms);
    if (rc != RM_OK) {
        return rc;
    }
    (void)rm_proto_tx_poll(&app->tx, now_ms);
    return RM_OK;
}

rm_err_t am_app_feed(am_app_t *app, const uint8_t *data, size_t len)
{
    if ((app == NULL) || (!app->initialized)) {
        return RM_ERR_STATE;
    }
    app->last_tx_error = RM_OK;
    app->last_cmd_error = RM_OK;
    if (rm_proto_rx_feed(&app->rx, data, len) != RM_PROTO_OK) {
        return RM_ERR_IO;
    }
    /* A full transport queue or a rejected command must be visible to the
     * caller, not swallowed by the void RX callback.  Preserve OVERFLOW
     * distinctly so the transport-full case is not flattened to I/O. */
    if (app->last_tx_error == RM_ERR_OVERFLOW) {
        return RM_ERR_OVERFLOW;
    }
    return (app->last_cmd_error != RM_OK) ? app->last_cmd_error
                                          : app->last_tx_error;
}

rm_err_t am_app_on_samples(am_app_t *app, const uint16_t *samples,
                           size_t samples_per_ch, bool half)
{
    if ((app == NULL) || (!app->initialized)) {
        return RM_ERR_STATE;
    }
    if (samples == NULL) {
        return RM_ERR_PARAM;
    }
    if ((samples_per_ch == 0u) || (samples_per_ch > AM_ATTACK_SAMPLES)) {
        return RM_ERR_LEN;
    }
    if (!app_selfsample_ok(app, samples, samples_per_ch)) {
        return RM_OK;
    }
    return am_attack_on_samples(&app->attack, samples, samples_per_ch, half);
}

rm_err_t am_app_dispatch(am_app_t *app, uint16_t cmd, const uint8_t *payload,
                         size_t len)
{
    uint8_t proto_err = 0u;
    am_cmd_frame_t frame;

    if ((app == NULL) || (!app->initialized)) {
        return RM_ERR_STATE;
    }
    memset(&frame, 0, sizeof(frame));
    frame.cmd = cmd;
    frame.payload = payload;
    frame.len = (uint16_t)len;
    frame.receiver_type = 0xFFu;
    frame.receiver_id = 0xFFu;
    return am_commands_dispatch(&app->commands, &frame, &proto_err);
}
