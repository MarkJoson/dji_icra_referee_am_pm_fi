#include "fi/fi_app.h"

#include "rm/core/endian.h"
#include "rm/crypto/crc.h"
#include "rm/proto/frame.h"
#include "rm/proto/wire.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static fi_app_t *app_from_send(void *ctx)
{
    return (fi_app_t *)ctx;
}

static rm_err_t app_send(void *ctx, uint16_t cmd, uint8_t flags,
                         const uint8_t *payload, size_t len)
{
    fi_app_t *app = app_from_send(ctx);

    if (app->send == NULL) {
        return RM_ERR_UNSUPPORTED;
    }
    return app->send(app->send_ctx, cmd, flags, payload, len);
}

static rm_err_t app_reply(void *ctx, uint16_t cmd, uint8_t flags,
                          const uint8_t *payload, size_t len)
{
    return app_send(ctx, cmd, flags, payload, len);
}

/* The reference 10 ms item walks up to four inventoried card slots and reads
 * each slot's 8-byte record.  With the 0x1605 write flag set it programs every
 * slot that does not already hold the requested record; otherwise it queues
 * each CRC-valid record for the 100 ms 0x1600 report.  The write flag stays
 * set until 0x1606 clears it, so a card presented later is programmed too. */
#define FI_APP_CARD_SCAN_MAX 4u

void fi_app_card_tick(fi_app_t *app)
{
    size_t cards;
    size_t slot;
    size_t start;
    size_t i;

    if (app == NULL) {
        return;
    }
    cards = app->rfid.uid_count;
    if (cards > FI_APP_CARD_SCAN_MAX) {
        cards = FI_APP_CARD_SCAN_MAX;
    }
    /* Rotate which slot is read first so sustained dual-card traffic cannot
     * starve a high slot behind a busy/low one. */
    start = (cards != 0u) ? ((size_t)app->card_cursor % cards) : 0u;
    app->card_cursor =
        (uint8_t)((cards != 0u) ? ((start + 1u) % cards) : 0u);

    if (app->commands.write_pending) {
        uint8_t target[FI_RFID_UID_LEN];
        rm_err_t last = RM_ERR_NOT_FOUND;
        rm_err_t first_error = RM_OK;

        memcpy(target, app->commands.write_uid, FI_RFID_UID_LEN);
        if (!fi_rfid_uid_crc_valid(target)) {
            rm_crc16_append(target, FI_RFID_UID_LEN);
        }
        for (i = 0u; i < cards; ++i) {
            uint8_t current[FI_RFID_UID_LEN];
            rm_err_t err;

            slot = (start + i) % cards;
            err = fi_rfid_read_uid(&app->rfid, (uint8_t)slot, current);

            if (err != RM_OK) {
                if (first_error == RM_OK) {
                    first_error = err;
                }
                last = err;
                continue;
            }
            if (fi_rfid_uid_crc_valid(current) &&
                (memcmp(current, target, FI_RFID_UID_LEN) == 0)) {
                last = RM_OK;
                continue;
            }
            last = fi_rfid_write_record(&app->rfid, (uint8_t)slot, target);
            if ((last != RM_OK) && (first_error == RM_OK)) {
                first_error = last;
            }
        }
        /* One card failing must not be hidden by a later card that already
         * holds the requested record. */
        app->write_status = (first_error != RM_OK) ? first_error : last;
        app->write_attempts = 0u;
        app->commands.read_pending = false;
        return;
    }

    app->commands.read_pending = false;
    for (i = 0u; i < cards; ++i) {
        uint8_t record[FI_RFID_UID_LEN];

        slot = (start + i) % cards;
        if ((fi_rfid_read_uid(&app->rfid, (uint8_t)slot, record) == RM_OK) &&
            fi_rfid_uid_crc_valid(record)) {
            (void)fi_uid_queue_add(&app->uidq, record);
        }
    }
}

static void work_10ms(void *ctx)
{
    fi_app_t *app = (fi_app_t *)ctx;
    uint8_t polled[FI_APP_CARD_SCAN_MAX][FI_RFID_UID_LEN];

    (void)fi_rfid_tick(&app->rfid, fi_hal_now_ms(app->hal));
    app->rfid_ready = app->rfid.ready;
    /* Inventory fills the slot table inside fi_rfid_tick(); the polled list
     * itself is only drained here.  Reports come from record reads below. */
    (void)fi_rfid_take_polled(&app->rfid, polled, FI_APP_CARD_SCAN_MAX);
    fi_app_card_tick(app);
}

static void work_100ms(void *ctx)
{
    fi_app_t *app = (fi_app_t *)ctx;
    (void)fi_report_drain(&app->reporter, fi_uid_queue_count(&app->uidq), app->desc.request[3]);
}

static void work_500ms(void *ctx)
{
    fi_app_t *app = (fi_app_t *)ctx;
    (void)fi_report_heartbeat(&app->reporter);
    (void)fi_led_blink_tick(&app->led);
}

void fi_app_init(fi_app_t *app, const fi_hal_t *hal)
{
    memset(app, 0, sizeof(*app));
    app->hal = hal;
    app->reply_can_id = 0x0FEu;
    app->reply_type = 0xFFu;
    app->reply_id = 0xFFu;
}

void fi_app_set_send(fi_app_t *app, fi_app_send_fn send, void *ctx)
{
    app->send = send;
    app->send_ctx = ctx;
}

rm_err_t fi_app_start(fi_app_t *app)
{
    rm_err_t first = RM_OK;
    rm_err_t rc;

    fi_descriptor_init(&app->desc, app->hal);
    rc = fi_descriptor_load(&app->desc);
    if (rc != RM_OK) {
        first = rc;
    }
    memcpy(app->device_uid, &app->desc.raw[FI_DESC_UID_OFF], FI_DESC_UID_LEN);
    fi_descriptor_set_device_uid(&app->desc, app->device_uid);
    fi_led_init(&app->led, app->hal);
    fi_uid_queue_init(&app->uidq);
    fi_report_init(&app->reporter, &app->uidq, app_send, app);

    fi_commands_init(&app->commands, app->hal, &app->rfid, &app->led,
                     &app->desc, app_reply, app);

    fi_scheduler_init(&app->scheduler, app->hal);
    (void)fi_scheduler_register(&app->scheduler, 10u, work_10ms, app);
    (void)fi_scheduler_register(&app->scheduler, 100u, work_100ms, app);
    (void)fi_scheduler_register(&app->scheduler, 500u, work_500ms, app);

    fi_rfid_default_ops_init(&app->chip_ops, app->hal);
    /* fi_rfid_init() already performs the chip reset/init sequence. */
    rc = fi_rfid_init(&app->rfid, app->hal, &app->chip_ops.ops);
    app->rfid_ready = (rc == RM_OK);
    app->initialized = true;
    if (first != RM_OK) {
        return first;
    }
    return rc;
}

rm_err_t fi_app_poll(fi_app_t *app, uint32_t now_ms)
{
    rm_err_t rc;

    if (!app->initialized) {
        return RM_ERR_STATE;
    }
    rc = fi_scheduler_poll(&app->scheduler, now_ms);
    if (app->commands.reset_requested) {
        app->commands.reset_requested = false;
        fi_hal_system_reset(app->hal);
    }
    return rc;
}

rm_err_t fi_app_handle_frame(fi_app_t *app, const fi_cmd_frame_t *frame)
{
    if (!app->initialized) {
        return RM_ERR_STATE;
    }
    return fi_commands_handle(&app->commands, frame);
}

static void fi_app_map_frame(const rm_frame_t *src, fi_cmd_frame_t *dst)
{
    memset(dst, 0, sizeof(*dst));
    dst->cmd = src->cmd;
    dst->flags = src->flags;
    dst->robot_type = src->robot.type;
    dst->robot_id = src->robot.id;
    dst->receiver_type = src->receiver.type;
    dst->receiver_id = src->receiver.id;
    dst->sender_type = src->sender.type;
    dst->sender_id = src->sender.id;
    dst->seq = src->seq;
    dst->payload = src->payload;
    dst->payload_len = src->payload_len;
}

static fi_app_can_source_t *fi_app_can_source(fi_app_t *app, uint32_t can_id)
{
    unsigned i;
    uint32_t now = fi_hal_now_ms(app->hal);
    fi_app_can_source_t *slot = NULL;

    for (i = 0u; i < FI_APP_CAN_SOURCES; ++i) {
        if (app->can_src[i].used && (app->can_src[i].can_id == can_id)) {
            /* A stale prefix from the same ID must not swallow the next
             * frame after a sender restarts. */
            if ((app->can_src[i].len != 0u) &&
                ((uint32_t)(now - app->can_src[i].last_rx_ms) >=
                 FI_APP_CAN_SOURCE_TIMEOUT_MS)) {
                app->can_src[i].len = 0u;
            }
            app->can_src[i].last_use = ++app->can_use_seq;
            app->can_src[i].last_rx_ms = now;
            return &app->can_src[i];
        }
        if ((!app->can_src[i].used) && (slot == NULL)) {
            slot = &app->can_src[i];
        }
    }
    if (slot == NULL) {
        /* Recycle the least-recently-used idle slot, or a partial stream
         * that has been silent past the timeout.  A fresh interleaved frame
         * is never discarded. */
        for (i = 0u; i < FI_APP_CAN_SOURCES; ++i) {
            fi_app_can_source_t *cand = &app->can_src[i];

            if (!cand->used) {
                continue;
            }
            if ((cand->len != 0u) &&
                ((uint32_t)(now - cand->last_rx_ms) <
                 FI_APP_CAN_SOURCE_TIMEOUT_MS)) {
                continue;
            }
            if ((slot == NULL) || (cand->last_use < slot->last_use)) {
                slot = cand;
            }
        }
    }
    if (slot == NULL) {
        return NULL;
    }
    slot->used = true;
    slot->can_id = can_id;
    slot->len = 0u;
    slot->last_use = ++app->can_use_seq;
    slot->last_rx_ms = now;
    return slot;
}

rm_err_t fi_app_handle_can(fi_app_t *app, uint32_t can_id,
                           const uint8_t *data, uint8_t len)
{
    fi_app_can_source_t *src;
    rm_err_t first_cmd_err = RM_OK;

    if ((app == NULL) || (!app->initialized)) {
        return RM_ERR_STATE;
    }
    if ((data == NULL) || (len > 8u)) {
        return RM_ERR_PARAM;
    }
    src = fi_app_can_source(app, can_id);
    if (src == NULL) {
        return RM_ERR_NOMEM;
    }
    if ((src->len + (size_t)len) > sizeof(src->buf)) {
        src->len = 0u;
        return RM_ERR_OVERFLOW;
    }
    if (len != 0u) {
        memcpy(&src->buf[src->len], data, len);
        src->len += len;
        src->last_rx_ms = fi_hal_now_ms(app->hal);
    }

    while (src->len >= 3u) {
        size_t start = 0u;
        size_t consumed = 0u;
        size_t need_b;
        uint16_t word;
        rm_frame_t frame;
        fi_cmd_frame_t cmd;
        rm_proto_err_t rc;

        while ((start < src->len) && (src->buf[start] != 0x5Au)) {
            ++start;
        }
        if (start != 0u) {
            memmove(src->buf, &src->buf[start], src->len - start);
            src->len -= start;
            if (src->len < 3u) {
                break;
            }
        }
        word = rm_get_le16(&src->buf[1]);
        need_b = 15u + (size_t)(word & 0x0FFFu) + 2u;
        rc = rm_frame_parse(&rm_wire_fi, src->buf, src->len, &frame,
                            &consumed);
        if (rc == RM_PROTO_OK) {
            fi_app_map_frame(&frame, &cmd);
            if (fi_cmd_address_matches(&app->commands, &cmd) &&
                ((frame.flags & RM_FRAME_ACK_RESP) == 0u)) {
                rm_err_t cmd_rc;

                app->reply_can_id = can_id;
                app->reply_type = frame.sender.type;
                app->reply_id = frame.sender.id;
                if (rm_frame_ack_requested(&frame) && (app->send_ack != NULL)) {
                    rm_err_t ack_rc = app->send_ack(app->send_ctx, &frame);

                    if (first_cmd_err == RM_OK) {
                        first_cmd_err = ack_rc;
                    }
                }
                cmd_rc = fi_commands_handle(&app->commands, &cmd);
                if (first_cmd_err == RM_OK) {
                    first_cmd_err = cmd_rc;
                }
            }
            memmove(src->buf, &src->buf[consumed], src->len - consumed);
            src->len -= consumed;
            continue;
        }
        if ((rc == RM_PROTO_ERR_SHORT) || (src->len < need_b)) {
            break;
        }
        memmove(src->buf, &src->buf[1], src->len - 1u);
        src->len -= 1u;
    }
    return first_cmd_err;
}
