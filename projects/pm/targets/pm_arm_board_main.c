/*
 * PM board application entry point for the STM32F405RG adapter.
 *
 * UART5 carries the MC link. USART1 carries service protocol and shell bytes.
 * Standard CAN transports FI and AM frames. USART6 carries the A5 extension.
 *
 * The ADC DMA completion callback only snapshots the nine samples; the main
 * loop applies a snapshot with the elapsed period, so a 100 ms report burst
 * or a blocking shell command can never run inside the DMA interrupt.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "pm_board_stm32f4.h"
#include "pm/pm_app.h"
#include "pm_proto.h"
#include "rm/proto/ctx.h"
#include "rm/proto/dispatch.h"
#include "rm/proto/frame.h"
#include "rm/proto/msgpool.h"
#include "rm/proto/rx.h"
#include "rm/proto/transport.h"
#include "rm/proto/wire.h"

#define PM_BOARD_UART_CHUNK 64u
#define PM_BOARD_ADC_PERIOD_MS 2u

void _init(void) {}
void _fini(void) {}

/* newlib's snprintf (the shell %f path) can reach _sbrk.  Bound it to a
 * fixed arena so a formatting call can never grow the heap into the stack. */
#define PM_BOARD_HEAP_BYTES 4096u
static uint8_t g_heap[PM_BOARD_HEAP_BYTES] __attribute__((aligned(8)));
static size_t g_heap_used;

void *_sbrk(ptrdiff_t incr)
{
    size_t need = ((size_t)incr + 7u) & ~(size_t)7u;
    void *p;

    if ((incr < 0) || (need > (PM_BOARD_HEAP_BYTES - g_heap_used))) {
        return (void *)-1;
    }
    p = &g_heap[g_heap_used];
    g_heap_used += need;
    return p;
}

static pm_app_t g_app;
static rm_proto_ctx_t g_proto;
/* Original port table at 0x200006e0 reserves 13 CAN1 and 10 CAN2 streams. */
typedef struct {
    rm_proto_rx_t rx;
    uint16_t id;
    uint8_t port;
    bool active;
} pm_input_t;
static pm_input_t mc_input, service_input, can1_inputs[13], can2_inputs[10];
static rm_msgpool_t g_msgpool;
static uint8_t g_msgpool_arena[512];
static rm_transport_t g_transport;

typedef struct {
    uint8_t type, port;
    uint16_t base;
} pm_route_t;

static const pm_route_t routes[] = {
    {5,1,0x100}, {3,1,0x110}, {4,1,0x120}, {6,1,0x130}, {14,1,0x159},
    {2,2,0x140}, {1,3,0}, {16,1,0x170}, {0x80,3,0}, {0x81,0,0},
    {0x93,1,0}, {0,3,0}
};
static struct learned_route {
    bool used;
    uint8_t attr;
    pm_route_t route;
    uint32_t seen;
} learned[32];

static pm_route_t static_route(uint8_t type)
{
    for (size_t i = 0; i < sizeof(routes)/sizeof(routes[0]); ++i) {
        if (routes[i].type == type) {
            return routes[i];
        }
    }
    return routes[sizeof(routes) / sizeof(routes[0]) - 1u];
}

static void learn_source(pm_input_t *in, const uint8_t *src)
{
    uint32_t now = pm_hal_now_ms(g_app.hal);
    size_t slot = sizeof(learned) / sizeof(learned[0]) - 1u;
    for (size_t i = 0; i < sizeof(learned)/sizeof(learned[0]); ++i) {
        struct learned_route *r = &learned[i];
        if (r->used && now - r->seen <= 2000u &&
            r->route.type == src[0] && r->route.port == in->port &&
            r->attr == (src[1] & 31u)) {
            r->seen = now;
            return;
        }
        if (!r->used || now - r->seen > 2000u) {
            if (i < slot) slot = i;
        }
    }
    if (static_route(src[0]).port != in->port) {
        memmove(learned + 1, learned, slot * sizeof(learned[0]));
        learned[0] = (struct learned_route){
            .used = true, .attr = src[1] & 31u, .seen = now,
            .route = {src[0], in->port, in->id}
        };
    }
}

static rm_err_t write_port(uint8_t port, uint16_t id, const uint8_t *wire, size_t len)
{
    if (port == 1u || port == 2u) {
        return pm_can_motor_send(&g_app.can, port, id, wire, len);
    }
    return pm_hal_uart_send(g_app.hal, port == 0u ? PM_UART_SHELL : PM_UART_PROTOCOL,
                            wire, len);
}

static rm_err_t route_wire(const uint8_t *wire, size_t len, uint8_t ingress)
{
    const uint8_t *dest = wire + ((wire[2] >> 4) ? 6 : 7);
    pm_route_t route = static_route(dest[0]);
    uint8_t attr = dest[1] & 31u;
    uint32_t now = pm_hal_now_ms(g_app.hal);
    for (size_t i = 0; i < sizeof(learned)/sizeof(learned[0]); ++i) {
        const struct learned_route *r = &learned[i];
        if (r->used && r->route.type == dest[0] && r->attr == attr &&
            now - r->seen <= 2000u) {
            route = r->route;
            break;
        }
    }
    if (route.port == ingress) {
        return RM_OK;
    }
    if (dest[0] == 0xffu || attr == 31u) {
        rm_err_t result = RM_OK;
        for (uint8_t port = 0; port < 4; ++port) {
            if (port != ingress) {
                rm_err_t rc = write_port(port, 0xfeu, wire, len);
                if (rc != RM_OK) {
                    result = rc;
                }
            }
        }
        return result;
    }
    uint16_t id = (uint16_t)(route.base < 0x200u ? route.base + attr : route.base - 0x100u);
    return write_port(route.port, id, wire, len);
}

rm_err_t pm_board_route_wire(const uint8_t *wire, size_t len)
{
    return route_wire(wire, len, 0xffu);
}

static bool receive_wire(void *user, const uint8_t *wire, size_t len)
{
    pm_input_t *in = user;
    const uint8_t *dest = wire + ((wire[2] >> 4) ? 6 : 7);
    rm_addr_t receiver = {dest[0], dest[1]};
    learn_source(in, dest + 2);
    if (receiver.type != g_proto.local.type || receiver.id != g_proto.local.id) {
        (void)route_wire(wire, len, in->port);
    }
    return rm_router_accept(&g_proto.local, &receiver);
}

/* Business replies use HAL frame_send. Transport ACKs send complete frames. */
static rm_err_t proto_transport_init(rm_transport_t *t,
                                     const rm_transport_cfg_t *cfg)
{
    (void)t;
    (void)cfg;
    return RM_OK;
}

static rm_err_t proto_transport_send(rm_transport_t *t, const uint8_t *data,
                                     size_t len)
{
    (void)t;
    return pm_board_route_wire(data, len);
}

static size_t proto_transport_read(rm_transport_t *t, uint8_t *buf,
                                   size_t cap)
{
    (void)t;
    (void)buf;
    (void)cap;
    return 0u;
}

static void proto_transport_poll(rm_transport_t *t)
{
    (void)t;
}

static const rm_transport_ops_t k_proto_transport_ops = {
    .init = proto_transport_init,
    .send = proto_transport_send,
    .read = proto_transport_read,
    .poll = proto_transport_poll,
};

static rm_proto_ctx_t *g_rx_ctx;
static pm_cmd_ctx_t *g_rx_commands;

static void board_rx_cb(void *user, const rm_frame_t *frame)
{
    (void)user;
    if ((g_rx_ctx != NULL) && (g_rx_commands != NULL)) {
        if (!rm_router_accept_frame(&g_rx_ctx->local, frame)) {
            return;
        }
        if ((frame->flags & RM_FRAME_ACK_RESP) != 0u) {
            pm_board_stm32f4_receive_ack(frame);
            return;
        }
        if (rm_frame_ack_requested(frame)) {
            uint8_t ack[RM_FRAME_ACK_WIRE_LEN];
            rm_addr_t robot = {g_rx_commands->state.robot_type,
                               g_rx_commands->state.robot_id};
            rm_addr_t sender = {g_rx_ctx->local.type, g_rx_ctx->local.id};
            size_t len = rm_frame_pack_ack(&rm_wire_pm, frame, robot, sender,
                                            ack);

            (void)rm_transport_send(g_rx_ctx->transport, ack, len);
        }
        (void)rm_proto_ctx_handle(g_rx_ctx, frame, g_rx_commands);
    }
}

static void init_input(pm_input_t *in, uint8_t port, uint16_t id)
{
    in->port = port;
    in->id = id;
    in->active = true;
    (void)rm_proto_rx_init(&in->rx, &rm_wire_pm, board_rx_cb, in);
    in->rx.route_wire = receive_wire;
}

static void can_input(void *user, uint8_t bus, uint32_t id,
                      const uint8_t *data, uint8_t len)
{
    pm_input_t *inputs = bus == 1u ? can1_inputs : can2_inputs;
    size_t count = bus == 1u ? 13u : 10u;
    pm_input_t *free_slot = NULL;
    (void)user;
    for (size_t i = 0; i < count; ++i) {
        if (inputs[i].active && inputs[i].id == id) {
            (void)rm_proto_rx_feed(&inputs[i].rx, data, len);
            return;
        }
        if (!free_slot && (!inputs[i].active || inputs[i].rx.len == 0u)) {
            free_slot = &inputs[i];
        }
    }
    if (free_slot) {
        init_input(free_slot, bus, (uint16_t)id);
        (void)rm_proto_rx_feed(&free_slot->rx, data, len);
    }
}

/* Runs in the DMA2_Stream0 interrupt.  The reference runs the fast
 * protection on every completed frame, so do not defer/coalesce frames to
 * the main loop; only the blocking 0x1805 uplink is deferred. */
static void board_adc_cb(void *user, const uint16_t *samples, size_t count)
{
    (void)user;
    if ((samples != NULL) && (count >= PM_ADC_CHANNELS)) {
        (void)pm_app_on_adc_isr(&g_app, samples, count,
                                PM_BOARD_ADC_PERIOD_MS);
    }
}

/* 0xE1..0xEF debug records are drained by pm_app_poll and written to the
 * service UART with the command id on the wire. */
static rm_err_t board_debug_consumer(void *user, uint16_t cmd,
                                     const uint8_t *data, size_t len)
{
    const pm_hal_t *hal = (const pm_hal_t *)user;
    uint8_t frame[2u + PM_CMD_DEBUG_BUF_LEN];

    if (len > PM_CMD_DEBUG_BUF_LEN) {
        return RM_ERR_LEN;
    }
    frame[0] = (uint8_t)(cmd & 0xFFu);
    frame[1] = (uint8_t)(cmd >> 8);
    if (len != 0u) {
        (void)memcpy(&frame[2], data, len);
    }
    return pm_hal_uart_send(hal, PM_UART_SHELL, frame, len + 2u);
}

static void init_protocol(void)
{
    rm_local_addr_t local;
    const rm_cmd_entry_t *table;
    size_t table_count = 0u;
    /* The protocol address is fixed independently of the robot identity. */
    pm_proto_bind(&g_app.commands);
    table = pm_proto_table(&table_count);
    (void)rm_msgpool_init(&g_msgpool, g_msgpool_arena,
                          sizeof(g_msgpool_arena), RM_MSG_HDR_SIZE_PM);
    init_input(&mc_input, 3, 0);
    init_input(&service_input, 0, 0);
    g_app.can.standard_rx_only = true;
    pm_can_motor_set_rx_callback(&g_app.can, can_input, NULL);
    g_transport.ops = &k_proto_transport_ops;
    g_transport.impl = NULL;
    local.type = PM_PROTO_LOCAL_TYPE;
    local.id = PM_PROTO_LOCAL_ID;
    (void)rm_proto_ctx_init(&g_proto, &rm_wire_pm, &local, &g_msgpool,
                            &mc_input.rx, &g_transport, table,
                            table_count);
    g_rx_ctx = &g_proto;
    g_rx_commands = &g_app.commands;
}

int main(void)
{
    const pm_hal_t *hal;
    uint8_t chunk[PM_BOARD_UART_CHUNK];

    hal = pm_board_stm32f4_init();
    if (!pm_board_stm32f4_ready()) {
        pm_board_stm32f4_stop();
    }

    pm_app_init(&g_app, hal);
    if (pm_app_start(&g_app) != RM_OK) {
        pm_board_stm32f4_stop();
    }
    pm_board_stm32f4_bind_app(&g_app);
    pm_commands_set_debug_consumer(&g_app.commands, board_debug_consumer,
                                   (void *)hal);
    if ((hal->ops != NULL) && (hal->ops->adc_scan_start != NULL)) {
        (void)hal->ops->adc_scan_start(board_adc_cb, NULL, hal->user);
    }

    init_protocol();

    {
        uint32_t a5_got = 0u;
        uint32_t a5_len = 0u;
        uint32_t a5_need = 0u;
        uint32_t a5_last_ms = pm_hal_now_ms(hal);

        for (;;) {
        uint32_t now = pm_hal_now_ms(hal);
        size_t n;

        /* Expire a truncated A5 frame before consuming the UART FIFO: bytes
         * that queued up while the loop was stalled must not be swallowed by
         * the abandoned frame state.  Both the outer length tracker and the
         * inner A5 parser are reset together. */
        if ((a5_got != 0u) &&
            ((uint32_t)(now - a5_last_ms) > 20u)) {
            a5_got = 0u;
            a5_need = 0u;
            pm_app_reset_a5(&g_app);
        }
        while ((n = pm_board_stm32f4_uart_read(PM_UART_PROTOCOL, chunk,
                                               sizeof(chunk))) != 0u) {
            (void)rm_proto_rx_feed(&mc_input.rx, chunk, n);
        }
        while ((n = pm_board_stm32f4_uart_read(PM_UART_A5, chunk,
                                               sizeof(chunk))) != 0u) {
            size_t i;

            /* USART6 is dedicated to the A5 stream outside loopback tests. */
            for (i = 0u; i < n; ++i) {
                uint8_t byte = chunk[i];

                if ((a5_got == 0u) && (byte != 0xA5u)) {
                    /* Ignore bytes before the A5 header. */
                    continue;
                }
                a5_last_ms = now;
                if (pm_app_handle_a5_byte(&g_app, byte) == RM_ERR_CRC) {
                    /* The inner state machine resynchronised on a bad
                     * header/CRC; drop the outer length accounting too so
                     * following shell bytes are not swallowed. */
                    a5_got = 0u;
                    a5_need = 0u;
                    continue;
                }
                if (a5_got == 0u) {
                    a5_got = 1u;
                    a5_len = 0u;
                } else if (a5_got == 1u) {
                    a5_len = byte;
                    a5_got = 2u;
                } else if (a5_got == 2u) {
                    a5_len |= (uint32_t)byte << 8;
                    a5_got = 3u;
                    a5_need = 9u + a5_len;
                    if (a5_len > 0x200u) {
                        a5_got = 0u;
                    }
                } else {
                    ++a5_got;
                    if (a5_got == a5_need) {
                        a5_got = 0u;
                        a5_need = 0u;
                    }
                }
            }
        }
        while ((n = pm_board_stm32f4_uart_read(PM_UART_SHELL, chunk,
                                               sizeof(chunk))) != 0u) {
            (void)rm_proto_rx_feed(&service_input.rx, chunk, n);
            (void)pm_shell_feed(&g_app.shell, chunk, n);
        }

        pm_board_stm32f4_poll(&g_app);
        /* RX processing may have advanced the time (a heartbeat can land
         * after the loop's first sample); poll with a fresh instant so the
         * watchdog never sees an RX timestamp from the "future". */
        now = pm_hal_now_ms(hal);
        (void)pm_app_poll(&g_app, now);
        }
    }
}
