/*
 * AM board entry point and CAN wire transport for the STM32F303CB adapter.
 *
 * The AM application emits and consumes 0x5A A/B frames as a byte stream.
 * On this board the stream is carried inside classic CAN frames: outbound
 * frame bytes are fragmented into 8-byte CAN frames on the module address
 * 0x240 + robot_type.  Inbound frames arrive on the reference filter IDs
 * extracted by the HAL: 0x140+type, 0x250 and 0x240+type (the 11-bit form
 * of the programmed high-halfword encodings).  Each CAN payload is handed
 * directly to the application's streaming 0x5A parser, which handles
 * partial frames, multiple frames per burst and the vendor zero-type B
 * header extension.
 *
 * RAM note: the AM application plus the FFT tables already consume ~29 KiB
 * of the 32 KiB part.  The adapter keeps its transport compact: a 68-entry
 * fragment queue (enough for one 530-byte wire frame) and a 16-entry raw
 * CAN ring; there is no separate reassembly buffer.
 *
 * Everything below runs in the main loop.  The CAN1 RX ISR only copies raw
 * frames into the adapter ring; the ADC DMA ISR only calls the app sample
 * callbacks (which use the raw telemetry can_send path).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "am_board_stm32f3.h"
#include "am/am_app.h"
#include "rm/proto/transport.h"
#include "rm/types.h"

/* 530-byte maximum wire frame -> 67 fragments; one spare entry. */
#define AM_BOARD_CAN_TX_DEPTH 68u
#define AM_BOARD_STREAM_LEN (RM_PROTO_MAX_WIRE_LEN + 1u)
/* Reference RX0: 0x140+group and 0xFE carry the 0x5A protocol stream;
 * 0x240+group is a raw armor-hit event, 0x250/0x150 are raw flags and
 * 0x350 posts one payload word to the task mailbox.  TX uses 0x240+group. */
#define AM_BOARD_WIRE_ID_BASE 0x240u
#define AM_BOARD_RX_ID_A_BASE 0x140u
#define AM_BOARD_PROTO_ID 0x0FEu
#define AM_BOARD_RAW_HIT_BASE 0x240u
#define AM_BOARD_RAW_250 0x250u
#define AM_BOARD_RAW_150 0x150u
#define AM_BOARD_RAW_350 0x350u
#define AM_BOARD_TYPE_MASK 0x1Fu

static am_app_t g_app;

/* ----------------------------------------------------------------------- */
/* Outbound wire-frame transport                                           */
/* ----------------------------------------------------------------------- */

typedef struct {
    uint8_t len;
    uint8_t data[RM_CAN_DATA_MAX];
} am_can_frag_t;

typedef struct {
    rm_transport_t base;
    am_can_frag_t frames[AM_BOARD_CAN_TX_DEPTH];
    uint32_t can_id; /* fixed for the queued burst */
    size_t head;
    size_t count;
    uint32_t drops;
} am_can_transport_t;

static am_can_transport_t g_can_tx;

static uint8_t board_group(void)
{
    return g_app.params.record.group;
}

static rm_err_t am_can_transport_init(rm_transport_t *t,
                                      const rm_transport_cfg_t *cfg)
{
    am_can_transport_t *tx = (am_can_transport_t *)t->impl;

    (void)cfg;
    if (tx == NULL) {
        return RM_ERR_PARAM;
    }
    tx->head = 0u;
    tx->count = 0u;
    tx->drops = 0u;
    return RM_OK;
}

static rm_err_t am_can_transport_send(rm_transport_t *t, const uint8_t *data,
                                      size_t len)
{
    am_can_transport_t *tx = (am_can_transport_t *)t->impl;
    size_t needed;
    size_t off = 0u;

    if ((tx == NULL) || ((data == NULL) && (len != 0u))) {
        return RM_ERR_PARAM;
    }
    if (len > (size_t)RM_PROTO_MAX_WIRE_LEN) {
        return RM_ERR_LEN;
    }
    if (len == 0u) {
        return RM_OK;
    }
    needed = (len + (size_t)RM_CAN_DATA_MAX - 1u) /
             (size_t)RM_CAN_DATA_MAX;
    if ((tx->count + needed) > (size_t)AM_BOARD_CAN_TX_DEPTH) {
        ++tx->drops;
        return RM_ERR_OVERFLOW;
    }

    if (tx->count == 0u) {
        /* The reference module address is 0x240 + robot_type; the same
         * value drives its first RX filter and its raw UID report. */
        tx->can_id =
            (uint32_t)AM_BOARD_WIRE_ID_BASE + (uint32_t)board_group();
    }
    while (off < len) {
        size_t chunk = len - off;
        am_can_frag_t *frag =
            &tx->frames[(tx->head + tx->count) %
                        (size_t)AM_BOARD_CAN_TX_DEPTH];

        if (chunk > (size_t)RM_CAN_DATA_MAX) {
            chunk = (size_t)RM_CAN_DATA_MAX;
        }
        frag->len = (uint8_t)chunk;
        memset(frag->data, 0, sizeof(frag->data));
        memcpy(frag->data, &data[off], chunk);
        ++tx->count;
        off += chunk;
    }
    return RM_OK;
}

static size_t am_can_transport_read(rm_transport_t *t, uint8_t *buf,
                                    size_t cap)
{
    (void)t;
    (void)buf;
    (void)cap;
    return 0u;
}

static void am_can_transport_poll(rm_transport_t *t)
{
    (void)t;
}

static const rm_transport_ops_t k_am_can_ops = {
    .init = am_can_transport_init,
    .send = am_can_transport_send,
    .read = am_can_transport_read,
    .poll = am_can_transport_poll,
};

static void am_can_transport_setup(am_can_transport_t *tx)
{
    memset(tx, 0, sizeof(*tx));
    tx->base.ops = &k_am_can_ops;
    tx->base.impl = tx;
}

/* Drop queued fragments so a runtime group change cannot send new replies
 * on the previous group's CAN ID.  The diagnostic drop count survives. */
static void board_can_tx_reset(void)
{
    uint32_t drops = g_can_tx.drops;

    am_can_transport_setup(&g_can_tx);
    g_can_tx.drops = drops;
}

static void board_can_flush(const am_hal_t *hal)
{
    while (g_can_tx.count != 0u) {
        const am_can_frag_t *frag = &g_can_tx.frames[g_can_tx.head];
        rm_err_t rc;

        if ((hal == NULL) || (hal->can_send == NULL)) {
            return;
        }
        rc = hal->can_send(hal->ctx, g_can_tx.can_id, frag->data, frag->len);
        if (rc == RM_ERR_BUSY) {
            return; /* mailboxes full: retry on the next main-loop pass */
        }
        if (rc != RM_OK) {
            ++g_can_tx.drops; /* never stall the queue on one fragment */
        }
        g_can_tx.head = (g_can_tx.head + 1u) % (size_t)AM_BOARD_CAN_TX_DEPTH;
        --g_can_tx.count;
    }
}

/* ----------------------------------------------------------------------- */
/* Inbound reassembly                                                      */
/* ----------------------------------------------------------------------- */

static bool board_is_wire_id(uint32_t id)
{
    uint32_t group = (uint32_t)board_group();

    return (id == (AM_BOARD_RX_ID_A_BASE + group)) ||
           (id == AM_BOARD_PROTO_ID);
}

static uint32_t g_wire_drops;      /* abandoned frames, one count each */
static uint32_t g_rx_internal_errors; /* frame-level parser errors */
static uint32_t g_rx_internal_bytes;  /* resynchronisation bytes skipped */
static uint8_t g_filtered_group;
static uint32_t g_active_wire_id;
static uint32_t g_last_wire_ms;
static bool g_wire_active;

static void board_can_drain(const am_hal_t *hal)
{
    uint32_t id;
    uint8_t data[8];
    uint8_t len;
    uint8_t drain_group = board_group();

    for (;;) {
        if (board_group() != drain_group) {
            /* A 0x1005 parsed earlier in this drain changed the group.  Hold
             * the remaining FIFO and the TX queue for the rebind path. */
            return;
        }
        if (!am_board_stm32f3_can_read(&id, data, &len)) {
            break;
        }
        /* Raw business frames are single CAN messages, never 0x5A stream
         * fragments.  Reference 0800836C handling. */
        if (id == (AM_BOARD_RAW_HIT_BASE + (uint32_t)board_group())) {
            am_params_set_armor_state(&g_app.params, 2u, 2u);
            am_app_note_uid_gate(&g_app);
            continue;
        }
        if (id == AM_BOARD_RAW_250) {
            am_app_note_250(&g_app);
            continue;
        }
        if (id == AM_BOARD_RAW_150) {
            am_app_note_150(&g_app);
            continue;
        }
        if (id == AM_BOARD_RAW_350) {
            if (len >= 1u) {
                am_app_post_mailbox(&g_app, data[0]);
            }
            continue;
        }
        if (!board_is_wire_id(id)) {
            continue; /* unrelated IDs are not part of the wire stream */
        }
        /* Do not let fragments from two CAN IDs share one parser state: if
         * a partial frame exists from another ID, drop it first. */
        if (g_wire_active && (g_active_wire_id != id) &&
            (g_app.rx.len != 0u)) {
            g_rx_internal_errors += g_app.rx.errors;
            g_rx_internal_bytes += g_app.rx.dropped;
            am_app_reset_rx(&g_app);
            ++g_wire_drops;
        }
        g_wire_active = true;
        g_active_wire_id = id;
        g_last_wire_ms = am_hal_now_ms(hal);
        /* Feed the streaming parser directly: it handles partial frames and
         * the vendor zero-type B header extension, which an outer length
         * slicer would cut one byte early.  Parser overflow is already
         * accumulated in rx.errors; a failed reply is counted in
         * g_can_tx.drops, so a non-OK return is not counted again here. */
        (void)am_app_feed(&g_app, data, len);
    }
    board_can_flush(hal);
}

uint32_t am_board_wire_drops(void)
{
    return g_wire_drops + g_can_tx.drops + g_rx_internal_errors +
           g_app.rx.errors;
}

uint32_t am_board_wire_drop_bytes(void)
{
    return g_rx_internal_bytes + g_app.rx.dropped;
}

/* ----------------------------------------------------------------------- */
/* Entry point                                                             */
/* ----------------------------------------------------------------------- */

void _init(void) {}
void _fini(void) {}

static void board_stop(const am_hal_t *hal)
{
    if ((hal != NULL) && (hal->fault_indicate != NULL)) {
        hal->fault_indicate(hal->ctx, true);
    }
    for (;;) {
        /* Interrupts stay enabled so a watchdog/SysTick keeps running; the
         * fault pins stay high. */
    }
}

int main(void)
{
    const am_hal_t *hal;

    hal = am_board_stm32f3_init();
    if (!am_board_stm32f3_ready()) {
        board_stop(hal);
    }

    am_app_init(&g_app, hal);
    am_can_transport_setup(&g_can_tx);
    am_app_set_transport(&g_app, &g_can_tx.base);
    if (am_app_start(&g_app) != RM_OK) {
        board_stop(hal);
    }
    /* Parameters are loaded now; install the RX filters for the configured
     * robot type and enable the CAN1 RX0 interrupt. */
    if (!am_board_stm32f3_bind_app(&g_app)) {
        board_stop(hal);
    }
    g_filtered_group = g_app.params.record.group;

    for (;;) {
        uint32_t now = am_hal_now_ms(hal);

        if (g_wire_active && (g_app.rx.len != 0u) &&
            ((uint32_t)(now - g_last_wire_ms) > 20u)) {
            /* A truncated CAN frame must not block the next complete one. */
            g_rx_internal_errors += g_app.rx.errors;
            g_rx_internal_bytes += g_app.rx.dropped;
            am_app_reset_rx(&g_app);
            g_wire_active = false;
            ++g_wire_drops;
        }
        (void)am_app_poll(&g_app, now);
        /* poll() can complete auto-addressing and change the group.  Rebind
         * before any frame is drained/sent this iteration; if the filters
         * cannot be reprogrammed, hold CAN traffic and retry next loop. */
        if (g_app.params.record.group != g_filtered_group) {
            if (am_board_stm32f3_bind_app(&g_app)) {
                am_app_rebind_address(&g_app);
                board_can_tx_reset();
                g_filtered_group = g_app.params.record.group;
                board_can_drain(hal);
            }
        } else {
            board_can_drain(hal);
        }
    }
}
