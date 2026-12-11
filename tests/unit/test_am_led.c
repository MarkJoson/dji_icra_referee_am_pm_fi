#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "am/am_led.h"
#include "am/am_params.h"
#include "test_am_common.h"

static const uint8_t k_uid[AM_PARAMS_UID_SIZE] = {
    0x30u, 0x31u, 0x32u, 0x33u, 0x34u, 0x35u,
    0x36u, 0x37u, 0x38u, 0x39u, 0x3Au, 0x3Bu};

typedef struct {
    unsigned calls;
    uint8_t timer[4];
    uint8_t channel[4];
    uint16_t duty[4];
} pwm_mock_t;

static rm_err_t mock_pwm(void *ctx, uint8_t timer, uint8_t channel,
                         uint16_t permille)
{
    pwm_mock_t *m = (pwm_mock_t *)ctx;
    unsigned idx = m->calls % 4u;

    m->timer[idx] = timer;
    m->channel[idx] = channel;
    m->duty[idx] = permille;
    m->calls++;
    return RM_OK;
}

static rm_err_t prepare(am_params_t *params, am_led_t *led, pwm_mock_t *mock)
{
    static am_hal_t hal; /* must outlive prepare(): stored in led->hal */
    rm_err_t err;

    memset(&hal, 0, sizeof(hal));
    hal.ctx = mock;
    hal.tim_pwm_set_duty = mock_pwm;
    err = am_params_init(params, NULL, k_uid);
    if (err != RM_OK) {
        return err;
    }
    return am_led_init(led, &hal, params);
}

static int test_led_palette_and_effects(void)
{
    int fails = 0;
    size_t i;

    fails += am_test_check(AM_LED_COLOR_COUNT == 5u, "five colors");
    for (i = 0u; i < AM_LED_COLOR_COUNT; ++i) {
        fails += am_test_check(am_led_palette[i].id ==
                                   (uint8_t)(AM_LED_COLOR_FIRST + i),
                               "palette id 0x50..0x54");
        fails += am_test_check(am_led_palette[i].rgb != 0u,
                               "palette rgb present");
    }
    fails += am_test_check(am_led_color_rgb(0x50u) == am_led_palette[0].rgb,
                           "color lookup 0x50");
    fails += am_test_check(am_led_color_rgb(0x54u) == am_led_palette[4].rgb,
                           "color lookup 0x54");
    fails += am_test_check(am_led_color_rgb(0x7Fu) == 0u,
                           "unknown color lookup");
    fails += am_test_check(AM_LED_EFFECT_STEADY == 0x6D3Du,
                           "steady effect id preserved");
    fails += am_test_check(AM_LED_EFFECT_BREATH == 0xB8D5u,
                           "breath effect id preserved");
    return fails;
}

static int test_led_steady_and_brightness(void)
{
    static am_params_t params;
    static am_led_t led;
    pwm_mock_t mock;
    int fails = 0;

    memset(&mock, 0, sizeof(mock));
    fails += am_test_check(prepare(&params, &led, &mock) == RM_OK,
                           "led prepare");
    fails += am_test_check(am_led_set_color(&led, 0u, 0x50u) == RM_OK,
                           "led set red");
    fails += am_test_check(am_led_set_color(&led, 0u, 0x7Fu) ==
                               RM_ERR_PARAM,
                           "led rejects unknown color id");

    fails += am_test_check(am_led_set_brightness(&led, 0u, 200u) == RM_OK,
                           "led set brightness");
    fails += am_test_check(am_led_set_effect(&led, 0u,
                                              AM_LED_EFFECT_STEADY) == RM_OK,
                           "led steady effect");
    fails += am_test_check(am_led_tick(&led, 0u) == RM_OK, "led tick");
    fails += am_test_check(mock.timer[0] == 3u, "channel 0 maps to TIM3");
    fails += am_test_check(mock.channel[0] == 4u, "channel 0 maps to CH4");
    fails += am_test_check(mock.duty[0] == 784u, "duty = 200*1000/255");

    /* Global brightness byte (config +0x0B) scales the channel. */
    am_params_set_config_word(&params, 0x00800000u);
    fails += am_test_check(am_led_tick(&led, 0u) == RM_OK,
                           "led tick with global brightness");
    fails += am_test_check(mock.duty[0] == 392u,
                           "global brightness halves duty");

    am_params_set_config_word(&params, 0x00FF0000u);
    fails += am_test_check(am_led_set_brightness(&led, 0u, 0xFFu) == RM_OK,
                           "led full brightness");
    fails += am_test_check(am_led_tick(&led, 0u) == RM_OK, "led full tick");
    fails += am_test_check(mock.duty[0] == 1000u, "full duty 1000 permille");
    return fails;
}

static int test_led_breathing(void)
{
    static am_params_t params;
    static am_led_t led;
    pwm_mock_t mock;
    int fails = 0;

    memset(&mock, 0, sizeof(mock));
    fails += am_test_check(prepare(&params, &led, &mock) == RM_OK,
                           "breath prepare");
    (void)am_led_set_brightness(&led, 0u, 0xFFu);
    fails += am_test_check(am_led_set_effect(&led, 0u,
                                              AM_LED_EFFECT_BREATH) == RM_OK,
                           "breath effect set");

    fails += am_test_check(am_led_tick(&led, 0u) == RM_OK, "breath t0");
    fails += am_test_check(mock.duty[0] == 0u, "breath starts dark");
    fails += am_test_check(am_led_tick(&led, 500u) == RM_OK, "breath t500");
    fails += am_test_check(mock.duty[0] == 498u, "breath rising");
    fails += am_test_check(am_led_tick(&led, 1000u) == RM_OK, "breath t1000");
    fails += am_test_check(mock.duty[0] == 1000u, "breath peak");
    fails += am_test_check(am_led_tick(&led, 1500u) == RM_OK, "breath t1500");
    fails += am_test_check(mock.duty[0] == 498u, "breath falling");
    fails += am_test_check(am_led_tick(&led, 2000u) == RM_OK, "breath wrap");
    fails += am_test_check(mock.duty[0] == 0u, "breath wraps to dark");
    return fails;
}

static int test_led_commands(void)
{
    static am_params_t params;
    static am_led_t led;
    pwm_mock_t mock;
    uint8_t payload[16];
    int fails = 0;

    memset(&mock, 0, sizeof(mock));
    fails += am_test_check(prepare(&params, &led, &mock) == RM_OK,
                           "led cmd prepare");

    payload[0] = 1u;
    payload[1] = 200u;
    payload[2] = 0u;
    payload[3] = 100u;
    fails += am_test_check(am_led_on_command(&led, AM_LED_CMD_CHANNEL,
                                              payload, 3u) == RM_ERR_LEN,
                           "0x2B short rejected");
    fails += am_test_check(am_led_on_command(&led, AM_LED_CMD_CHANNEL,
                                              payload, 4u) == RM_OK,
                           "0x2B accepted");
    fails += am_test_check(led.brightness[0] == 200u, "0x2B brightness a");
    fails += am_test_check(led.brightness[1] == 100u, "0x2B brightness b");

    memset(payload, 0, sizeof(payload));
    payload[2] = 2u;
    payload[3] = 0x51u;
    fails += am_test_check(am_led_on_command(&led, AM_LED_CMD_FRAME_START,
                                              payload, 11u) == RM_ERR_LEN,
                           "0x100B short rejected");
    fails += am_test_check(am_led_on_command(&led, AM_LED_CMD_FRAME_START,
                                              payload, 12u) == RM_OK,
                           "0x100B accepted");
    fails += am_test_check(led.color[2] == 0x51u, "0x100B sets channel color");

    payload[0] = 0u;
    payload[1] = 77u;
    payload[2] = 0u;
    fails += am_test_check(am_led_on_command(&led, AM_LED_CMD_FRAME_DATA,
                                              payload, 3u) == RM_OK,
                           "0x100C accepted");
    fails += am_test_check(led.brightness[0] == 77u, "0x100C brightness");

    payload[2] = 2u;
    fails += am_test_check(am_led_on_command(&led, AM_LED_CMD_FRAME_END,
                                              payload, 12u) == RM_OK,
                           "0x100D accepted");

    fails += am_test_check(am_led_on_command(&led, AM_LED_CMD_ERROR,
                                              payload, 1u) == RM_OK,
                           "0x1102 accepted");
    fails += am_test_check(led.fault, "0x1102 sets fault");
    (void)am_led_tick(&led, 0u);
    fails += am_test_check(mock.duty[0] == 1000u, "fault forces full brightness");

    payload[0] = 2u;
    fails += am_test_check(am_led_on_command(&led, AM_LED_CMD_GROUP,
                                              payload, 1u) == RM_OK,
                           "0x2E accepted");
    fails += am_test_check(led.group_color == 6u, "0x2E low group -> color 6");
    payload[0] = 5u;
    fails += am_test_check(am_led_on_command(&led, AM_LED_CMD_GROUP,
                                              payload, 1u) == RM_OK,
                           "0x2E high group accepted");
    fails += am_test_check(led.group_color == AM_LED_COLOR_INVALID,
                           "0x2E high group -> 0xFF");

    fails += am_test_check(am_led_on_command(&led, 0x9999u, payload, 1u) ==
                               RM_ERR_UNSUPPORTED,
                           "unknown led command");
    fails += am_test_check(am_led_on_command(&led, AM_LED_CMD_CHANNEL,
                                              NULL, 4u) == RM_ERR_PARAM,
                           "null led payload");
    return fails;
}

AM_TEST_CASE(test_led_palette_and_effects);
AM_TEST_CASE(test_led_steady_and_brightness);
AM_TEST_CASE(test_led_breathing);
AM_TEST_CASE(test_led_commands);
