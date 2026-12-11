#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "am/am_commands.h"
#include "rm/core/endian.h"
#include "test_am_common.h"

static const uint8_t k_uid[AM_PARAMS_UID_SIZE] = {
    0x10u, 0x11u, 0x12u, 0x13u, 0x14u, 0x15u,
    0x16u, 0x17u, 0x18u, 0x19u, 0x1Au, 0x1Bu};

static const uint16_t k_expected_ids[AM_CMD_COUNT] = {
    0x0004u, 0x0005u, 0x0006u, 0x002Bu, 0x002Eu, 0x002Fu, 0x0031u, 0x0032u,
    0x0080u, 0x0081u, 0x0085u, 0x0100u, 0x1005u, 0x1007u, 0x1009u, 0x100Au,
    0x100Eu, 0x1010u, 0x1011u, 0x1012u, 0x1013u, 0x1015u, 0x1016u, 0x1017u,
    0x1018u, 0x101Au, 0x101Bu, 0x1100u, 0x1103u, 0x1500u, 0x1506u};

typedef struct {
    unsigned responses;
    unsigned events;
    uint16_t last_response_cmd;
    uint16_t last_event_cmd;
    size_t last_response_len;
    size_t last_event_len;
    uint8_t response[512];
    uint8_t event[512];
    unsigned resets;
} capture_t;

static rm_err_t capture_response(void *user, uint16_t cmd, const uint8_t *data,
                                 size_t len)
{
    capture_t *cap = (capture_t *)user;

    cap->responses++;
    cap->last_response_cmd = cmd;
    cap->last_response_len = len;
    if ((data != NULL) && (len <= sizeof(cap->response))) {
        memcpy(cap->response, data, len);
    }
    return RM_OK;
}

static rm_err_t capture_event(void *user, uint16_t cmd, const uint8_t *data,
                              size_t len)
{
    capture_t *cap = (capture_t *)user;

    cap->events++;
    cap->last_event_cmd = cmd;
    cap->last_event_len = len;
    if ((data != NULL) && (len <= sizeof(cap->event))) {
        memcpy(cap->event, data, len);
    }
    return RM_OK;
}

static void capture_reset(void *user)
{
    capture_t *cap = (capture_t *)user;

    cap->resets++;
}

static rm_err_t mock_pwm(void *ctx, uint8_t timer, uint8_t channel,
                         uint16_t permille)
{
    RM_UNUSED(ctx);
    RM_UNUSED(timer);
    RM_UNUSED(channel);
    RM_UNUSED(permille);
    return RM_OK;
}

static int test_commands_table(void)
{
    static const struct {
        uint16_t cmd;
        uint16_t min_len;
        uint16_t max_len;
    } expected[] = {
        {0x0004u, 2u, 2u},     {0x0005u, 4u, 4u},
        {0x0006u, 4u, 4u},     {0x002Bu, 4u, 4u},
        {0x002Eu, 1u, 1u},     {0x002Fu, 0u, 0u},
        {0x0031u, 0x15u, 0x15u}, {0x0032u, 0u, 0u},
        {0x0080u, 0u, 1u},     {0x0081u, 0u, 0u},
        {0x0085u, 0u, 0u},     {0x0100u, 0u, 0x200u},
        {0x1005u, 1u, 1u},     {0x1007u, 0x20u, 0x20u},
        {0x1009u, 0u, 0u},     {0x100Au, 0u, 0u},
        {0x100Eu, 1u, 1u},     {0x1010u, 0u, 0u},
        {0x1011u, 13u, 13u},   {0x1012u, 0u, 0u},
        {0x1013u, 0u, 0u},     {0x1015u, 1u, 8u},
        {0x1016u, 0u, 0u},     {0x1017u, 12u, 12u},
        {0x1018u, 0u, 1u},     {0x101Au, 0x30u, 0x30u},
        {0x101Bu, 0u, 0u},     {0x1100u, 8u, 8u},
        {0x1103u, 4u, 4u},     {0x1500u, 0u, 8u},
        {0x1506u, 0u, 0u}
    };
    size_t i;
    int fails = 0;

    fails += am_test_check(AM_CMD_COUNT == 31u, "31 AM commands");
    fails += am_test_check(RM_ARRAY_SIZE(expected) == AM_CMD_COUNT,
                           "expected length table size");
    for (i = 0u; i < RM_ARRAY_SIZE(expected); ++i) {
        fails += am_test_check(am_cmd_table[i].cmd == expected[i].cmd &&
                                   am_cmd_table[i].min_len ==
                                       expected[i].min_len &&
                                   am_cmd_table[i].max_len ==
                                       expected[i].max_len,
                               "command exact length window");
    }
    fails += am_test_check((sizeof(am_cmd_table) / sizeof(am_cmd_table[0])) ==
                               AM_CMD_COUNT,
                           "table size matches count");
    for (i = 0u; i < AM_CMD_COUNT; ++i) {
        fails += am_test_check(am_cmd_table[i].cmd == k_expected_ids[i],
                               "command id and order");
        fails += am_test_check(am_cmd_table[i].min_len <=
                                   am_cmd_table[i].max_len,
                               "command length window");
        if (i > 0u) {
            fails += am_test_check(am_cmd_table[i - 1u].cmd <
                                       am_cmd_table[i].cmd,
                                   "command table sorted/unique");
        }
        fails += am_test_check(am_cmd_table[i].handler != NULL,
                               "command handler present");
    }
    return fails;
}

static int test_commands_length_rejection(void)
{
    static uint8_t payload[0x202];
    static am_params_t params;
    static am_attack_t attack;
    static am_led_t led;
    am_hal_t hal;
    am_commands_ctx_t ctx;
    capture_t cap;
    size_t i;
    int fails = 0;

    memset(&hal, 0, sizeof(hal));
    hal.tim_pwm_set_duty = mock_pwm;
    memset(&cap, 0, sizeof(cap));
    memset(payload, 0, sizeof(payload));
    fails += am_test_check(am_params_init(&params, NULL, k_uid) == RM_OK,
                           "length params init");
    fails += am_test_check(am_attack_init(&attack, NULL, &params) == RM_OK,
                           "length attack init");
    fails += am_test_check(am_led_init(&led, &hal, &params) == RM_OK,
                           "length led init");
    memset(&ctx, 0, sizeof(ctx));
    ctx.params = &params;
    ctx.attack = &attack;
    ctx.led = &led;
    ctx.uid = k_uid;
    ctx.send_response = capture_response;
    ctx.send_event = capture_event;
    ctx.system_reset = capture_reset;
    ctx.user = &cap;

    for (i = 0u; i < AM_CMD_COUNT; ++i) {
        am_cmd_frame_t frame;
        uint8_t proto = 0u;
        rm_err_t err;

        memset(&frame, 0, sizeof(frame));
        frame.cmd = am_cmd_table[i].cmd;
        frame.payload = payload;
        if (am_cmd_table[i].min_len > 0u) {
            frame.len = (uint16_t)(am_cmd_table[i].min_len - 1u);
            err = am_commands_dispatch(&ctx, &frame, &proto);
            fails += am_test_check(err == RM_ERR_LEN,
                                   "short payload rejected");
            fails += am_test_check(proto == AM_PROTO_ERR_BAD_LEN,
                                   "short payload proto 0x1E");
        }
        frame.len = (uint16_t)(am_cmd_table[i].max_len + 1u);
        err = am_commands_dispatch(&ctx, &frame, &proto);
        fails += am_test_check(err == RM_ERR_LEN,
                               "long payload rejected");
        fails += am_test_check(proto == AM_PROTO_ERR_BAD_LEN,
                               "long payload proto 0x1E");
    }
    return fails;
}

static void commands_ctx_init(am_commands_ctx_t *ctx, am_params_t *params,
                              am_attack_t *attack, am_led_t *led,
                              capture_t *cap)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->params = params;
    ctx->attack = attack;
    ctx->led = led;
    ctx->uid = k_uid;
    ctx->send_response = capture_response;
    ctx->send_event = capture_event;
    ctx->system_reset = capture_reset;
    ctx->user = cap;
}

static rm_err_t dispatch_simple(am_commands_ctx_t *ctx, uint16_t cmd,
                                const uint8_t *payload, uint16_t len,
                                uint8_t *proto)
{
    am_cmd_frame_t frame;

    memset(&frame, 0, sizeof(frame));
    frame.cmd = cmd;
    frame.payload = payload;
    frame.len = len;
    return am_commands_dispatch(ctx, &frame, proto);
}

static rm_err_t mock_flash_write(void *ctx, am_flash_page_t page,
                                 const void *data, size_t len)
{
    (void)ctx;
    (void)page;
    (void)data;
    (void)len;
    return RM_OK;
}

static int test_commands_valid_and_errors(void)
{
    static am_params_t params;
    static am_attack_t attack;
    static am_led_t led;
    am_hal_t hal;
    am_commands_ctx_t ctx;
    capture_t cap;
    uint8_t proto = 0u;
    uint8_t payload[0x202];
    int fails = 0;
    uint8_t uid_req[13];

    memset(&hal, 0, sizeof(hal));
    hal.tim_pwm_set_duty = mock_pwm;
    hal.flash_write_page = mock_flash_write;
    memset(&cap, 0, sizeof(cap));
    memset(payload, 0, sizeof(payload));
    fails += am_test_check(am_params_init(&params, NULL, k_uid) == RM_OK,
                           "dispatch params init");
    params.hal = &hal;
    fails += am_test_check(am_attack_init(&attack, NULL, &params) == RM_OK,
                           "dispatch attack init");
    fails += am_test_check(am_led_init(&led, &hal, &params) == RM_OK,
                           "dispatch led init");
    commands_ctx_init(&ctx, &params, &attack, &led, &cap);

    fails += am_test_check(dispatch_simple(&ctx, 0x1234u, NULL, 0u, &proto) ==
                               RM_ERR_NOT_FOUND,
                           "unknown command");
    fails += am_test_check(proto == AM_PROTO_ERR_NO_HANDLER,
                           "unknown command proto 0x1D");
    fails += am_test_check(dispatch_simple(&ctx, 0x0000u, NULL, 0u, &proto) ==
                               RM_ERR_NOT_FOUND,
                           "command 0 unknown");
    fails += am_test_check(dispatch_simple(&ctx, 0x1006u, NULL, 0u, &proto) ==
                               RM_ERR_NOT_FOUND,
                           "unregistered id unknown");

    /* 0x04 sets robot type/id and reboots. */
    payload[0] = 5u;
    payload[1] = 3u;
    fails += am_test_check(dispatch_simple(&ctx, 0x04u, payload, 2u, &proto) ==
                               RM_OK,
                           "0x04 accepted");
    fails += am_test_check(proto == AM_PROTO_ERR_NONE, "0x04 proto ok");
    fails += am_test_check(params.record.robot_type == 5u, "0x04 robot type");
    fails += am_test_check(params.record.robot_id == 3u, "0x04 robot id");
    fails += am_test_check(cap.resets == 1u, "0x04 requests reset");

    /* 0x1017 threshold write, valid and invalid. */
    rm_put_le_f32(&payload[0], 2.0f);
    rm_put_le_f32(&payload[4], 6.0f);
    rm_put_le_f32(&payload[8], 3.0f);
    fails += am_test_check(dispatch_simple(&ctx, 0x1017u, payload, 12u,
                                           &proto) == RM_OK,
                           "0x1017 accepted");
    fails += am_test_check(am_params_beat_bias(&params) == 2.0f,
                           "0x1017 writes bias");
    fails += am_test_check(cap.last_response_cmd == 0x1017u, "0x1017 responds");
    fails += am_test_check(cap.last_response_len == 12u,
                           "0x1017 response length");
    rm_put_le_f32(&payload[0], 0.5f);
    fails += am_test_check(dispatch_simple(&ctx, 0x1017u, payload, 12u,
                                           &proto) == RM_ERR_PARAM,
                           "0x1017 rejects out-of-range bias");
    fails += am_test_check(proto == AM_PROTO_ERR_PARAM,
                           "0x1017 proto 0x19");
    fails += am_test_check(am_params_beat_bias(&params) == 2.0f,
                           "0x1017 keeps old bias on error");

    /* 0x2B LED channel command. */
    payload[0] = 1u;
    payload[1] = 200u;
    payload[2] = 0u;
    payload[3] = 100u;
    fails += am_test_check(dispatch_simple(&ctx, 0x2Bu, payload, 4u, &proto) ==
                               RM_OK,
                           "0x2B accepted");
    fails += am_test_check(led.brightness[0] == 200u, "0x2B brightness a");
    fails += am_test_check(led.brightness[1] == 100u, "0x2B brightness b");

    /* 0x1010 UID report. */
    fails += am_test_check(dispatch_simple(&ctx, 0x1010u, NULL, 0u, &proto) ==
                               RM_OK,
                           "0x1010 accepted");
    fails += am_test_check(cap.last_response_cmd == 0x1010u, "0x1010 cmd");
    fails += am_test_check(cap.last_response_len == 12u, "0x1010 length");
    fails += am_test_check(memcmp(cap.response, k_uid, 12u) == 0,
                           "0x1010 uid bytes");

    /* 0x1011 UID match updates the group and reboots. */
    uid_req[0] = 3u;
    memcpy(&uid_req[1], k_uid, 12u);
    fails += am_test_check(dispatch_simple(&ctx, 0x1011u, uid_req, 13u,
                                           &proto) == RM_OK,
                           "0x1011 accepted");
    fails += am_test_check(params.record.group == 3u, "0x1011 group");
    uid_req[1] ^= 0xFFu;
    fails += am_test_check(dispatch_simple(&ctx, 0x1011u, uid_req, 13u,
                                           &proto) == RM_ERR_NOT_FOUND,
                           "0x1011 uid mismatch");
    fails += am_test_check(proto == AM_PROTO_ERR_PARAM,
                           "0x1011 mismatch proto 0x19");

    /* 0x31 attack parameter save. */
    memset(payload, 0, sizeof(payload));
    payload[0] = 0xE4u;
    payload[1] = 0x09u;
    fails += am_test_check(dispatch_simple(&ctx, 0x31u, payload, 0x15u,
                                           &proto) == RM_OK,
                           "0x31 accepted");
    fails += am_test_check(params.record.attack_params[0] == 0xE4u,
                           "0x31 copies attack params");

    /* 0x1005 accepts the full 8-bit group range; 0xFF starts the reference
     * auto-addressing loop. */
    payload[0] = 0x10u;
    fails += am_test_check(dispatch_simple(&ctx, 0x1005u, payload, 1u,
                                           &proto) == RM_OK,
                           "0x1005 accepts group 0x10");
    fails += am_test_check(params.record.group == 0x10u,
                           "0x1005 stores 8-bit group");
    payload[0] = 0xFFu;
    fails += am_test_check(dispatch_simple(&ctx, 0x1005u, payload, 1u,
                                           &proto) == RM_OK,
                           "0x1005 starts auto-addressing");
    fails += am_test_check(ctx.addressing_active &&
                               (params.record.group == 0xFFu),
                           "0x1005 addressing state");

    /* 0x100 forward accepts up to 0x200 bytes and forwards them. */
    memset(payload, 0x5A, sizeof(payload));
    fails += am_test_check(dispatch_simple(&ctx, 0x100u, payload, 0x200u,
                                           &proto) == RM_OK,
                           "0x100 max payload accepted");
    fails += am_test_check(cap.last_response_cmd == 0x100u, "0x100 reply cmd");
    fails += am_test_check(cap.last_response_len == 0x200u, "0x100 reply length");
    fails += am_test_check(dispatch_simple(&ctx, 0x100u, payload, 0x201u,
                                           &proto) == RM_ERR_LEN,
                           "0x100 oversize rejected");

    /* 0x1103 mailbox latch and 0x100E reinit latch. */
    rm_put_le32(payload, 0xCAFEBABEu);
    fails += am_test_check(dispatch_simple(&ctx, 0x1103u, payload, 4u,
                                           &proto) == RM_OK,
                           "0x1103 accepted");
    fails += am_test_check(ctx.mailbox == 0xCAFEBABEu, "0x1103 latches value");
    payload[0] = 9u;
    fails += am_test_check(dispatch_simple(&ctx, 0x100Eu, payload, 1u,
                                           &proto) == RM_OK,
                           "0x100E accepted");
    fails += am_test_check(ctx.reinit_request == 9u, "0x100E latches value");

    /* 0x81 and 0x85 share a handler and answer 0x81. */
    fails += am_test_check(dispatch_simple(&ctx, 0x81u, NULL, 0u, &proto) ==
                               RM_OK,
                           "0x81 accepted");
    fails += am_test_check(cap.last_response_cmd == 0x81u, "0x81 response id");
    fails += am_test_check(dispatch_simple(&ctx, 0x85u, NULL, 0u, &proto) ==
                               RM_OK,
                           "0x85 accepted");
    fails += am_test_check(cap.last_response_cmd == 0x81u,
                           "0x85 shares 0x81 response");

    /* MC 0x1500 learns the robot identity from the header. */
    {
        am_cmd_frame_t heartbeat = {
            .cmd = 0x1500u,
            .sender_type = 1u,
            .robot_type = 7u,
            .robot_id = 1u
        };
        fails += am_test_check(am_commands_dispatch(&ctx, &heartbeat, &proto) ==
                                   RM_OK,
                               "0x1500 accepted");
        fails += am_test_check(params.record.robot_type == 7u,
                               "0x1500 robot type");
        fails += am_test_check(params.record.robot_id == 1u,
                               "0x1500 robot id");
    }

    /* 0x1506 reboots. */
    {
        unsigned before = cap.resets;
        fails += am_test_check(dispatch_simple(&ctx, 0x1506u, NULL, 0u,
                                               &proto) == RM_OK,
                               "0x1506 accepted");
        fails += am_test_check(cap.resets == (before + 1u),
                               "0x1506 requests reset");
    }

    fails += am_test_check(am_commands_dispatch(NULL, NULL, NULL) ==
                               RM_ERR_PARAM,
                           "dispatch rejects null context");
    return fails;
}

AM_TEST_CASE(test_commands_table);
AM_TEST_CASE(test_commands_length_rejection);
AM_TEST_CASE(test_commands_valid_and_errors);
