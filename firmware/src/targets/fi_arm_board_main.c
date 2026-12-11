#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "fi/fi_app.h"
#include "fi/fi_seq.h"
#include "fi/fi_tx_queue.h"
#include "fi_board_stm32f0.h"
#include "rm/crypto/crc.h"
#include "rm/proto/frame.h"
#include "rm/proto/wire.h"

#define FI_BOARD_CAN_ID 0x0FEu

static const fi_hal_t *g_hal;
static fi_seq_table_t g_seq;
static fi_tx_queue_t g_txq;

void _init(void) {}
void _fini(void) {}

#define FI_BOARD_FAILED_DEPTH 4u
static uint8_t g_failed_q[FI_BOARD_FAILED_DEPTH][FI_UID_LEN];
static uint8_t g_failed_head;
static uint8_t g_failed_count;
static uint32_t g_failed_lost;

/* A failed record is put back on the report queue.  When that queue is full
 * the UID waits here until the next main-loop pass instead of vanishing. */
static void board_failed_queue_push(const uint8_t uid[FI_UID_LEN])
{
    if (g_failed_count >= FI_BOARD_FAILED_DEPTH) {
        g_failed_head =
            (uint8_t)((g_failed_head + 1u) % FI_BOARD_FAILED_DEPTH);
        --g_failed_count;
        ++g_failed_lost;
    }
    memcpy(g_failed_q[(g_failed_head + g_failed_count) %
                      FI_BOARD_FAILED_DEPTH], uid, FI_UID_LEN);
    ++g_failed_count;
}

static void board_failed_repush(fi_app_t *app)
{
    while (g_failed_count != 0u) {
        const uint8_t *uid = g_failed_q[g_failed_head];
        fi_uid_add_result_t rc = fi_uid_queue_add(&app->uidq, uid);

        if (rc == FI_UID_FULL) {
            break;
        }
        g_failed_head =
            (uint8_t)((g_failed_head + 1u) % FI_BOARD_FAILED_DEPTH);
        --g_failed_count;
    }
}

static rm_err_t board_can_send(void *ctx, uint32_t can_id,
                               const uint8_t *data, uint8_t len)
{
    (void)ctx;
    return fi_hal_can_send(g_hal, can_id, data, len);
}

static void board_uid_failed(void *ctx,
                             const uint8_t uid[FI_RFID_UID_LEN])
{
    fi_app_t *app = (fi_app_t *)ctx;

    /* A permanently failed 0x1600 report goes back on the UID queue instead
     * of being lost with the dropped fragment chain. */
    if (app != NULL) {
        if (fi_uid_queue_add(&app->uidq, uid) == FI_UID_FULL) {
            board_failed_queue_push(uid);
        }
    }
}

static void board_flush_tx(void)
{
    fi_tx_queue_flush(&g_txq);
}

static uint32_t board_reply_can_id(uint8_t type, uint8_t id)
{
    if ((type == 0xFFu) || ((id & 0x1Fu) == 0x1Fu)) {
        return 0x0FFu;
    }
    return 0x220u + (uint32_t)(id & 0x1Fu);
}

static rm_err_t board_send_ack(void *ctx, const rm_frame_t *request)
{
    const fi_app_t *app = (const fi_app_t *)ctx;
    rm_addr_t robot = {app->commands.robot_type, app->commands.robot_id};
    rm_addr_t sender = {app->commands.local_type, app->commands.local_id};
    fi_tx_slot_t *slot = fi_tx_queue_claim(&g_txq);
    size_t len;

    if (slot == NULL) {
        return RM_ERR_BUSY;
    }
    len = rm_frame_pack_ack(&rm_wire_fi, request, robot, sender, slot->wire);
    return fi_tx_queue_commit(&g_txq, len,
                              board_reply_can_id(request->sender.type,
                                                 request->sender.id),
                              false, NULL);
}

static rm_err_t board_send(void *ctx, uint16_t cmd, uint8_t flags,
                           const uint8_t *payload, size_t len)
{
    rm_frame_t frame;
    const fi_app_t *app = (const fi_app_t *)ctx;
    size_t wire_len = 0u;
    rm_proto_err_t rc;
    fi_tx_slot_t *slot;
    uint32_t can_id;
    uint8_t route_type = 0xFFu;
    uint8_t route_id = 0xFFu;
    bool report_a = false;

    if ((g_hal == NULL) || (len > RM_PROTO_MAX_PAYLOAD) ||
        ((payload == NULL) && (len != 0u))) {
        return RM_ERR_PARAM;
    }
    if (cmd == 0x1600u) {
        /* Request byte 4 selects A (0) or B (1); byte 3 becomes the B-frame
         * flags.  Both forms go to the 0x1606 request descriptor. */
        report_a = (app != NULL) && (app->desc.request[4] == 0u);
    }
    memset(&frame, 0, sizeof(frame));
    frame.kind = ((cmd == 0x0033u) || (cmd == 0x0080u) ||
                  (cmd == FI_REPORT_HEARTBEAT_CMD) || report_a)
                     ? RM_FRAME_KIND_A
                     : RM_FRAME_KIND_B;
    frame.len_flags = (frame.kind == RM_FRAME_KIND_B) ? 1u : 0u;
    frame.robot.type = 2u;
    frame.robot.id = 0x0Fu;
    if (app != NULL) {
        frame.robot.type = app->commands.robot_type;
        frame.robot.id = app->commands.robot_id;
    }
    frame.receiver.type = 0xFFu;
    frame.receiver.id = 0xFFu;
    if (cmd == FI_REPORT_HEARTBEAT_CMD) {
        route_type = 1u;
        route_id = 0u;
        frame.receiver = (rm_addr_t){route_type, route_id};
    } else if (app != NULL) {
        route_type = app->reply_type;
        route_id = app->reply_id;
        if (cmd == 0x1600u) {
            /* The report always targets the 0x1606 request descriptor,
             * independent of unrelated frames received later. */
            route_type = app->desc.request[0];
            route_id = (uint8_t)((app->desc.request[1] << 5) |
                                 (app->desc.request[2] & 0x1Fu));
            frame.receiver.type = route_type;
            frame.receiver.id = route_id;
        } else {
            frame.receiver.type = route_type;
            frame.receiver.id = route_id;
        }
    }
    frame.sender.type = 4u;
    frame.sender.id = 0u;
    frame.cmd = cmd;
    frame.flags = flags;
    frame.payload_len = (uint16_t)len;
    if (len != 0u) {
        memcpy(frame.payload, payload, len);
    }
    slot = fi_tx_queue_claim(&g_txq);
    if (slot == NULL) {
        return RM_ERR_BUSY; /* both reply slots are draining */
    }
    if (!fi_seq_take(&g_seq, frame.receiver.type, frame.receiver.id, &frame.seq)) {
        return RM_ERR_NOT_FOUND;
    }
    if (frame.kind == RM_FRAME_KIND_A) {
        rc = rm_frame_pack_a(&rm_wire_fi, &frame, slot->wire,
                             sizeof(slot->wire), &wire_len);
    } else if ((cmd == 0x1600u) && (flags == 1u)) {
        /* Reference sends mode-1 B reports as plaintext with the mode bit
         * preserved.  Build the fallback frame, restore flags=1 and recompute
         * both CRCs. */
        bool was_enabled = rm_frame_crypto_enabled();

        rm_frame_crypto_set_enabled(false);
        rc = rm_frame_pack_b(&rm_wire_fi, &frame, slot->wire,
                             sizeof(slot->wire), &wire_len);
        rm_frame_crypto_set_enabled(was_enabled);
        if (rc == RM_PROTO_ERR_CRYPTO) {
            slot->wire[rm_wire_fi.b_flags_off] = 1u;
            rm_crc8_append(slot->wire, rm_wire_fi.b_crc8_off + 1u);
            rm_crc16_append(slot->wire, wire_len);
            rc = RM_PROTO_OK;
        }
    } else {
        rc = rm_frame_pack_b(&rm_wire_fi, &frame, slot->wire,
                             sizeof(slot->wire), &wire_len);
    }
    if ((rc != RM_PROTO_OK) && (rc != RM_PROTO_ERR_CRYPTO)) {
        return RM_ERR_IO;
    }
    can_id = FI_BOARD_CAN_ID;
    if ((app != NULL) &&
        ((cmd == 0x1600u) || (app->reply_can_id != 0u))) {
        /* Physical reply ID follows the requester sender/broadcast class. */
        can_id = board_reply_can_id(route_type, route_id);
    }
    return fi_tx_queue_commit(&g_txq, wire_len, can_id,
                              (cmd == 0x1600u) && (len == FI_UID_LEN),
                              payload);
}

rm_err_t fi_board_stm32f0_last_tx_error(void)
{
    return fi_tx_queue_last_error(&g_txq);
}

uint32_t fi_board_stm32f0_failed_records(void)
{
    return g_txq.failed_frames + g_failed_lost;
}

int main(void)
{
    static fi_app_t app;

    g_hal = fi_board_stm32f0_init();
    if (!fi_board_stm32f0_ready()) {
        for (;;) {
            /* Clock/CAN initialization failed; stay in a bounded safe state. */
        }
    }
    fi_app_init(&app, g_hal);
    fi_app_set_send(&app, board_send, &app);
    app.send_ack = board_send_ack;
    fi_board_stm32f0_bind_app(&app);
    fi_tx_queue_init(&g_txq, board_can_send, board_uid_failed, &app);
    (void)fi_app_start(&app);
    for (;;) {
        (void)fi_app_poll(&app, fi_hal_now_ms(g_hal));
        fi_board_stm32f0_poll(&app);
        board_flush_tx();
        board_failed_repush(&app);
    }
}
