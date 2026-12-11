#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "am/am_attack.h"
#include "am/am_commands.h"
#include "am/am_hal.h"
#include "am/am_led.h"
#include "am/am_params.h"
#include "am/am_telemetry.h"
#include "mock_am_hal.h"
#include "rm/types.h"

static int failures;
static int tx_count;
static int response_count;
static int event_count;
static uint16_t last_response_cmd;

static int check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        failures++;
        return 0;
    }
    return 1;
}

static rm_err_t tx_cb(void *user, uint16_t cmd, const uint8_t *data, size_t len)
{
    (void)user;
    (void)data;
    (void)len;
    (void)cmd;
    tx_count++;
    return RM_OK;
}

static rm_err_t response_cb(void *user, uint16_t cmd, const uint8_t *data,
                            size_t len)
{
    (void)user;
    (void)data;
    (void)len;
    response_count++;
    last_response_cmd = cmd;
    return RM_OK;
}

static rm_err_t event_cb(void *user, uint16_t cmd, const uint8_t *data,
                         size_t len)
{
    (void)user;
    (void)data;
    (void)len;
    (void)cmd;
    event_count++;
    return RM_OK;
}

static void attack_cb(void *user, uint16_t can_id, const uint8_t *data,
                      uint8_t len)
{
    (void)user;
    (void)can_id;
    (void)data;
    (void)len;
    event_count++;
}

int main(void)
{
    mock_am_hal_t mock;
    const am_hal_t *hal;
    am_params_t params;
    am_attack_t attack;
    am_led_t led;
    am_telemetry_t telemetry;
    am_commands_ctx_t commands;
    uint16_t adc[AM_ATTACK_CHANNELS * AM_ATTACK_SAMPLES];
    uint16_t means[AM_ATTACK_CHANNELS];
    am_cmd_frame_t frame;
    uint8_t proto_err = 0xEEu;
    rm_err_t rc;
    size_t ch;
    size_t i;

    mock_am_hal_init(&mock);
    hal = mock_am_hal_ops(&mock);

    rc = am_params_init(&params, hal, mock.uid);
    check(rc == RM_OK, "am_params_init");
    check(params.loaded || params.defaults_applied, "params loaded/defaulted");

    rc = am_attack_init(&attack, hal, &params);
    check(rc == RM_OK, "am_attack_init");
    am_attack_set_event_cb(&attack, attack_cb, NULL);

    rc = am_led_init(&led, hal, &params);
    check(rc == RM_OK, "am_led_init");

    rc = am_telemetry_init(&telemetry, hal, &params, tx_cb, NULL, mock.uid);
    check(rc == RM_OK, "am_telemetry_init");

    memset(&commands, 0, sizeof(commands));
    commands.hal = hal;
    commands.params = &params;
    commands.attack = &attack;
    commands.led = &led;
    commands.uid = mock.uid;
    commands.send_response = response_cb;
    commands.send_event = event_cb;

    for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
        for (i = 0u; i < AM_ATTACK_SAMPLES; ++i) {
            uint16_t v = (uint16_t)(2000u + ((i + ch) & 3u));
            if ((ch == 0u) && (i >= 100u) && (i < 140u)) {
                v = (uint16_t)(v + 1500u);
            }
            adc[ch * AM_ATTACK_SAMPLES + i] = v;
        }
        means[ch] = 2000u;
    }

    rc = am_attack_on_samples(&attack, adc, AM_ATTACK_SAMPLES, true);
    check(rc == RM_OK, "attack on_samples");
    am_telemetry_on_dma(&telemetry, 0u, means, 0.0f);
    check(mock_am_hal_can_count(&mock) > 0u, "0x100 telemetry sent");

    mock_am_hal_advance(&mock, 600u);
    rc = am_attack_tick(&attack, mock.now_ms);
    check(rc == RM_OK, "attack tick");
    rc = am_led_tick(&led, mock.now_ms);
    check(rc == RM_OK, "led tick");
    rc = am_telemetry_tick(&telemetry, mock.now_ms);
    check(rc == RM_OK, "telemetry tick");

    memset(&frame, 0, sizeof(frame));
    frame.cmd = 0x0080u;
    frame.receiver_type = 0xFFu;
    frame.receiver_id = 0xFFu;
    frame.len = 0u;
    rc = am_commands_dispatch(&commands, &frame, &proto_err);
    check(rc == RM_OK, "0x80 command success");
    check(proto_err == 0u, "0x80 proto_err");
    check(response_count > 0 && last_response_cmd == 0x0080u,
          "0x80 response sent");

    printf("am_host: %s (tx=%d resp=%d events=%d)\n",
           failures == 0 ? "PASS" : "FAIL", tx_count, response_count,
           event_count);
    return failures == 0 ? 0 : 1;
}
