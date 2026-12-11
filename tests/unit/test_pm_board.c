#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include "mock_pm_hal.h"
#include "mock_am_hal.h"
#include "am/am_app.h"

#define main pm_target_main
#define _sbrk pm_test_sbrk
#define _init pm_test_init
#define _fini pm_test_fini
int pm_target_main(void);
void *pm_test_sbrk(ptrdiff_t);
void pm_test_init(void);
void pm_test_fini(void);
#include "../../projects/pm/targets/pm_arm_board_main.c"
#undef main

static mock_pm_hal_t mock;
static uint8_t mc_wire[RM_PROTO_MAX_WIRE_LEN];
static size_t mc_len;
static unsigned service_writes;
static bool block_can;
static rm_err_t (*mock_can_send)(uint8_t, uint32_t, const uint8_t *, uint8_t, void *);

static rm_err_t capture_can(uint8_t bus, uint32_t id, const uint8_t *data,
                            uint8_t len, void *ctx)
{
    if (block_can && mock.can_count == 1u) {
        return RM_ERR_BUSY;
    }
    return mock_can_send(bus, id, data, len, ctx);
}

static rm_err_t capture_uart(uint8_t port, const uint8_t *data, size_t len, void *ctx)
{
    (void)ctx;
    if (port == 5u) {
        assert(len <= sizeof(mc_wire));
        memcpy(mc_wire, data, len);
        mc_len = len;
    } else if (port == 1u) {
        ++service_writes;
    }
    return RM_OK;
}

/* Board peripheral stubs. The protocol, router and CAN queues are real. */
const pm_hal_t *pm_board_stm32f4_init(void) { return &mock.hal; }
bool pm_board_stm32f4_ready(void) { return true; }
void pm_board_stm32f4_stop(void) { abort(); }
void pm_board_stm32f4_bind_app(struct pm_app *app) { (void)app; }
void pm_board_stm32f4_poll(struct pm_app *app) { (void)app; }
void pm_board_stm32f4_receive_ack(const rm_frame_t *frame) { (void)frame; }
size_t pm_board_stm32f4_uart_read(uint8_t port, uint8_t *buf, size_t cap)
{
    (void)port; (void)buf; (void)cap;
    return 0;
}

static void check_uid_roundtrip(void)
{
    mock_am_hal_t armor_hal;
    am_app_t armor;
    uint8_t query[32], reply[RM_PROTO_MAX_WIRE_LEN];
    size_t len, consumed;
    rm_frame_t frame = {.kind = RM_FRAME_KIND_B, .len_flags = 1,
                        .receiver = {2, 0xff}, .sender = {1, 0}, .cmd = 0x1010};
    mock_am_hal_init(&armor_hal);
    am_app_init(&armor, mock_am_hal_ops(&armor_hal));
    assert(am_app_start(&armor) == RM_OK);
    assert(rm_frame_pack_b(&rm_wire_am, &frame, query, sizeof(query), &len) == RM_PROTO_OK);
    assert(rm_proto_rx_feed(&mc_input.rx, query, len) == RM_PROTO_OK);
    assert(mock.can_count == 6 && service_writes == 1 && mc_len == 0);
    for (size_t i = 0; i < mock.can_count; ++i) {
        mock_pm_can_t *part = &mock.can[i];
        assert(part->id == 0xfe);
        if (part->bus == 2) {
            assert(am_app_feed(&armor, part->data, part->len) == RM_OK);
        }
    }
    do {
        len = rm_transport_read(&armor.transport.base, reply, sizeof(reply));
        assert(len && rm_frame_parse(&rm_wire_am, reply, len, &frame, &consumed) == RM_PROTO_OK);
    } while (frame.cmd != 0x1010);
    assert(frame.kind == RM_FRAME_KIND_B && frame.payload_len == 12 && frame.receiver.type == 1);
    for (size_t off = 0; off < len; off += 8) {
        size_t chunk = len - off > 8 ? 8 : len - off;
        assert(pm_can_motor_rx(&g_app.can, 2, 0x240, false, reply + off, (uint8_t)chunk) == RM_OK);
    }
    assert(mc_len == len && memcmp(reply, mc_wire, len) == 0);
}

static void check_routes(void)
{
    uint8_t wire[64];
    size_t len;
    rm_frame_t req = {.receiver = {4, 3}, .sender = {1,0}, .cmd = 0x1010};
    assert(rm_frame_pack_a(&rm_wire_pm, &req, wire, sizeof(wire), &len) == RM_PROTO_OK);
    mock.can_count = 0;
    assert(rm_proto_rx_feed(&mc_input.rx, wire, len) == RM_PROTO_OK);
    assert(mock.can_count == 2 && mock.can[0].bus == 1 && mock.can[0].id == 0x123);
    assert(memcmp(mock.can[0].data, wire, 8) == 0);
    req.receiver = (rm_addr_t){0xff,0xff};
    req.cmd = 0x1500;
    req.payload_len = 1;
    assert(rm_frame_pack_a(&rm_wire_pm, &req, wire, sizeof(wire), &len) == RM_PROTO_OK);
    size_t before = mock.can_count;
    assert(rm_proto_rx_feed(&mc_input.rx, wire, len) == RM_PROTO_OK);
    assert(mock.can_count == before); /* default port equals ingress */

    req.receiver = (rm_addr_t){0xf,0};
    req.sender = (rm_addr_t){4,1};
    assert(rm_frame_pack_a(&rm_wire_pm, &req, wire, sizeof(wire), &len) == RM_PROTO_OK);
    for (size_t i = 0; i < len; i += 8) {
        size_t n = len-i < 8 ? len-i : 8;
        can_input(NULL, 2, 0x241, wire+i, (uint8_t)n);
    }
    req.receiver = req.sender;
    req.sender = (rm_addr_t){1,0};
    assert(rm_frame_pack_a(&rm_wire_pm, &req, wire, sizeof(wire), &len) == RM_PROTO_OK);
    mock.now_ms += 2000;
    mock.can_count = 0;
    assert(pm_board_route_wire(wire,len) == RM_OK);
    assert(mock.can_count == 3 && mock.can[0].bus == 2 && mock.can[0].id == 0x141);
    mock.now_ms++;
    mock.can_count = 0;
    assert(pm_board_route_wire(wire,len) == RM_OK);
    assert(mock.can_count == 3 && mock.can[0].bus == 1 && mock.can[0].id == 0x121);
    mock.can_count = 0;
    block_can = true;
    assert(pm_board_route_wire(wire,len) == RM_OK && mock.can_count == 1);
    block_can = false;
    assert(pm_can_motor_flush(&g_app.can, 1) == RM_OK && mock.can_count == 3);
    size_t off = 0;
    for (size_t i = 0; i < mock.can_count; ++i) {
        assert(memcmp(mock.can[i].data, wire + off, mock.can[i].len) == 0);
        off += mock.can[i].len;
    }
    assert(off == len);
}

int main(void)
{
    mock_pm_hal_init(&mock);
    pm_hal_ops_t ops = *mock_pm_hal_ops(&mock)->ops;
    mock_can_send = ops.can_send;
    ops.can_send = capture_can;
    ops.uart_send = capture_uart;
    mock.hal.ops = &ops;
    pm_app_init(&g_app, &mock.hal);
    assert(pm_app_start(&g_app) == RM_OK);
    init_protocol();
    check_uid_roundtrip();
    check_routes();

    rm_frame_t hb = {.receiver = {1,0}, .sender = {4,0}, .cmd = 0x1500, .payload_len = 1};
    uint8_t wire[32];
    size_t len;
    assert(rm_frame_pack_a(&rm_wire_fi, &hb, wire, sizeof(wire), &len) == RM_PROTO_OK);
    assert(len == 17);
    mc_len = 0;
    can_input(NULL, 1, 0x220, wire, 8);
    can_input(NULL, 1, 0x221, wire, 8);
    can_input(NULL, 1, 0x220, wire + 8, 8);
    can_input(NULL, 1, 0x220, wire + 16, 1);
    assert(mc_len == len && memcmp(mc_wire, wire, len) == 0);
    return 0;
}
