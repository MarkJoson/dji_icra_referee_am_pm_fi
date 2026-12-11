/* Keep wire assertions active in Release host builds. */
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>

#include "mock_fi_hal.h"

/* Exercise the board's actual send callback and CAN queue with a mock HAL. */
#define main fi_board_firmware_main
#define _init fi_board_firmware_init
#define _fini fi_board_firmware_fini
int fi_board_firmware_main(void);
void fi_board_firmware_init(void);
void fi_board_firmware_fini(void);
#include "../../projects/fi/targets/fi_arm_board_main.c"
#undef main
#undef _init
#undef _fini

const fi_hal_t *fi_board_stm32f0_init(void)
{
    abort();
}

bool fi_board_stm32f0_ready(void)
{
    abort();
}

void fi_board_stm32f0_poll(fi_app_t *app)
{
    (void)app;
    abort();
}

void fi_board_stm32f0_bind_app(fi_app_t *app)
{
    (void)app;
    abort();
}

static void check_heartbeat(const mock_fi_hal_t *mock)
{
    uint8_t wire[17u];
    size_t len = 0u;
    size_t consumed = 0u;
    rm_frame_t frame;

    assert(mock->can_count == 3u);
    for (size_t i = 0u; i < mock->can_count; ++i) {
        const mock_fi_can_t *fragment = &mock->can[i];

        assert(fragment->id == 0x220u);
        assert(fragment->len == (i < 2u ? 8u : 1u));
        memcpy(wire + len, fragment->data, fragment->len);
        len += fragment->len;
    }
    assert(rm_frame_parse(&rm_wire_fi, wire, len, &frame, &consumed) ==
           RM_PROTO_OK);
    assert(consumed == len && frame.kind == RM_FRAME_KIND_A);
    assert(frame.cmd == FI_REPORT_HEARTBEAT_CMD && frame.payload_len == 1u &&
           frame.payload[0] == 0u);
    assert(frame.receiver.type == 1u && frame.receiver.id == 0u);
    assert(frame.sender.type == 4u && frame.sender.id == 0u);
}

int main(void)
{
    mock_fi_hal_t mock;
    fi_app_t app;
    rm_frame_t request = {.cmd = FI_CMD_SET_ADDRESS, .sender = {0x81u, 0x43u},
                          .receiver = {4u, 0u}, .payload_len = 2u,
                          .payload = {3u, 7u}};
    uint8_t wire[RM_PROTO_MAX_WIRE_LEN];
    size_t len = 0u;

    mock_fi_hal_init(&mock);
    g_hal = mock_fi_hal_ops(&mock);
    fi_app_init(&app, g_hal);
    fi_app_set_send(&app, board_send, &app);
    fi_tx_queue_init(&g_txq, board_can_send, board_uid_failed, &app);
    assert(fi_app_start(&app) == RM_ERR_TIMEOUT && app.initialized);
    assert(fi_app_poll(&app, 0u) == RM_OK);
    assert(fi_app_poll(&app, 499u) == RM_OK && mock.can_count == 0u);
    assert(fi_app_poll(&app, 500u) == RM_OK);
    check_heartbeat(&mock);
    mock.can_count = 0u;

    assert(rm_frame_pack_a(&rm_wire_fi, &request, wire, sizeof(wire), &len) ==
           RM_PROTO_OK && len == 18u);
    assert(fi_app_handle_can(&app, 0xFEu, wire, 8u) == RM_OK);
    assert(fi_app_handle_can(&app, 0xFEu, wire + 8u, 8u) == RM_OK);
    assert(fi_app_handle_can(&app, 0xFEu, wire + 16u, 2u) == RM_OK);
    assert(app.reply_type == request.sender.type &&
           app.reply_id == request.sender.id);

    assert(fi_app_poll(&app, 999u) == RM_OK && mock.can_count == 0u);
    assert(fi_app_poll(&app, 1000u) == RM_OK);
    check_heartbeat(&mock);
    mock.can_count = 0;
    for (uint8_t n = 0; n < 3; ++n) {
        uint8_t uid[FI_UID_LEN] = {n};
        (void)fi_uid_queue_add(&app.uidq, uid);
    }
    assert(fi_app_poll(&app, 1100u) == RM_OK);
    assert(fi_uid_queue_empty(&app.uidq));
    return 0;
}
