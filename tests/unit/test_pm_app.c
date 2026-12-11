#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "mock_pm_hal.h"
#include "pm/pm_a5.h"
#include "pm/pm_app.h"
#include "rm/core/endian.h"
#include "rm/types.h"

static int failures;
static int env_hook_calls;
static bool env_first_safe;
static pm_app_t *g_race_app;
static bool g_race_done;
static bool g_saw_on;

static void race_short_hook(void *user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)user;

    if ((!g_race_done) && (g_race_app != NULL) &&
        m->gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B0]) {
        g_race_done = true;
        m->fail_gpio_mask = (uint16_t)(1u << PM_GPIO_PIN_B0);
        (void)pm_protection_handle_short(&g_race_app->protection,
                                         PM_EXTI_CHASSIS);
    }
}

/* Simulates a new falling edge on the chassis line while the ON command is
 * driving the pin: the edge must survive the command's stale-edge clear. */
static void race_edge_hook(void *user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)user;

    if ((!g_race_done) && (g_race_app != NULL) &&
        m->gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B0]) {
        g_race_done = true;
        m->exti |= PM_EXTI_CHASSIS;
    }
}

static void saw_on_hook(void *user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)user;

    if (m->gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B0]) {
        g_saw_on = true;
    }
}

static int check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        failures++;
        return 0;
    }
    return 1;
}

static void check_safe_before_storage(void *user)
{
    mock_pm_hal_t *m = (mock_pm_hal_t *)user;

    if (env_hook_calls++ == 0) {
        env_first_safe = (!m->gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B0]) &&
                         (!m->gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B1]) &&
                         (!m->gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B2]) &&
                         (m->gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B10]);
    }
}

int main(void)
{
    mock_pm_hal_t mock;
    pm_app_t app;
    uint16_t adc[PM_ADC_CHANNELS];
    uint8_t payload[3];
    size_t i;

    mock_pm_hal_init(&mock);
    mock.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B0] = true;
    mock.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B1] = true;
    mock.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B2] = true;
    mock.env_get_hook = check_safe_before_storage;
    mock.env_get_user = &mock;
    pm_app_init(&app, mock_pm_hal_ops(&mock));
    check(pm_app_start(&app) == RM_OK, "pm_app_start");
    check(env_hook_calls > 0 && env_first_safe,
          "safe levels before first storage read");
    check(mock.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B0] == false,
          "pm_app startup output off");
    check(app.initialized, "pm_app initialized");

    /* A write acknowledged while the pin still reads high must fail startup
     * before any storage access. */
    {
        mock_pm_hal_t m2;
        pm_app_t a2;

        mock_pm_hal_init(&m2);
        m2.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B0] = true;
        m2.readback_high_mask = (uint16_t)(1u << PM_GPIO_PIN_B0);
        env_hook_calls = 0;
        env_first_safe = false;
        m2.env_get_hook = check_safe_before_storage;
        m2.env_get_user = &m2;
        pm_app_init(&a2, mock_pm_hal_ops(&m2));
        check(pm_app_start(&a2) == RM_ERR_IO, "stuck-high startup fails");
        check(env_hook_calls == 0, "stuck-high blocks storage access");
    }

    /* Shell communication self-test: the app poll must actually generate the
     * exchanges at the requested period and stop after `times`. */
    {
        mock_pm_hal_t m3;
        pm_app_t a3;

        mock_pm_hal_init(&m3);
        pm_app_init(&a3, mock_pm_hal_ops(&m3));
        check(pm_app_start(&a3) == RM_OK, "comm app start");
        check(pm_autotest_comm_start(&a3.autotest, 10u, 16u, 3u) == RM_OK,
              "comm start");
        check(pm_app_poll(&a3, 0u) == RM_OK, "comm first poll");
        check(a3.autotest.comm_checks == 1u && a3.autotest.seq == 1u,
              "comm immediate first exchange");
        m3.now_ms = 9u;
        check(pm_app_poll(&a3, 9u) == RM_OK, "comm not due");
        check(a3.autotest.comm_checks == 1u, "comm period pacing");
        m3.now_ms = 10u;
        check(pm_app_poll(&a3, 10u) == RM_OK, "comm second poll");
        check(a3.autotest.comm_checks == 2u && a3.autotest.seq == 2u,
              "comm second exchange");
        m3.now_ms = 20u;
        check(pm_app_poll(&a3, 20u) == RM_OK, "comm third poll");
        check(a3.autotest.comm_checks == 3u && a3.autotest.seq == 3u,
              "comm third exchange");
        m3.now_ms = 30u;
        check(pm_app_poll(&a3, 30u) == RM_OK, "comm done poll");
        check(a3.autotest.comm_checks == 3u, "comm stops after times");
        check(a3.autotest.comm_failures == 0u, "comm exchanges echoed");
    }

    for (i = 0u; i < PM_ADC_CHANNELS; ++i) {
        adc[i] = (uint16_t)(1000u + i);
    }
    check(pm_app_on_adc(&app, adc, PM_ADC_CHANNELS, 100u) == RM_OK,
          "pm_app adc");
    check(pm_app_poll(&app, 100u) == RM_OK, "pm_app poll 100");
    check(pm_app_poll(&app, 500u) == RM_OK, "pm_app poll 500");

    check(pm_app_handle_command(&app, PM_CMD_DEVICE_INFO, NULL, 0u) == RM_OK,
          "pm_app 0x80");
    check(mock.frame_count > 0u, "pm_app 0x80 frame");

    payload[0] = PM_OUT_ON;
    payload[1] = 0u;
    payload[2] = 0u;
    check(pm_app_handle_command(&app, PM_CMD_POWER_CTRL, payload, 3u) == RM_OK,
          "pm_app 0x1802");
    check(pm_output_state(&app.output, PM_OUT_CHASSIS) == 1u,
          "pm_app output on");

    check(pm_app_handle_short(&app, PM_EXTI_SHOOTER) == RM_OK,
          "pm_app short exti");
    check(pm_protection_is_shorted(&app.protection, 2u), "pm_app short latch");
    {
        size_t before = mock.frame_count;
        uint8_t zero = 0u;

        (void)pm_app_handle_command(&app, PM_CMD_ADDR_1500, &zero, 1u);
        mock_pm_hal_advance(&mock, 600u);
        app.last_heartbeat_ms = 0u;
        check(pm_app_poll(&app, mock.now_ms) == RM_OK, "short heartbeat poll");
        {
            int found = 0;

            for (size_t k = before; k < mock.frame_count; ++k) {
                if ((mock.frames[k].cmd == 0x1500u) &&
                    (mock.frames[k].len == 1u) &&
                    (mock.frames[k].data[0] == 0x62u)) {
                    found = 1;
                }
            }
            check(found, "short heartbeat reports shooter status");
        }
    }

    /* 0x32 must return the 4-byte prefix plus 17-byte cheakin blob. */
    {
        size_t before = mock.frame_count;
        check(pm_app_handle_command(&app, PM_CMD_CHEAKIN_READ, NULL, 0u) ==
                  RM_OK,
              "pm_app 0x32");
        check(mock.frame_count == before + 1u, "pm_app 0x33 sent");
        check(mock.frames[before].cmd == 0x0033u, "pm_app 0x33 cmd");
        check(mock.frames[before].len == 21u, "pm_app 0x33 len 21");
    }

    /* Communication watchdog: no message for >2500 ms forces all outputs off. */
    check(pm_output_set(&app.output, PM_OUT_CHASSIS, PM_OUT_ON) == RM_OK,
          "watchdog output on");
    app.comm_seen = false;
    check(pm_app_poll(&app, 4000u) == RM_ERR_TIMEOUT, "watchdog poll");
    check(app.protection.comm_lost, "watchdog comm_lost");
    check(pm_output_state(&app.output, PM_OUT_CHASSIS) == 0u,
          "watchdog output off");

    /* An ON command during comm loss must not defeat the forced shutdown. */
    {
        uint8_t on[3] = {PM_OUT_ON, 0u, 0u};
        uint8_t zero = 0u;

        check(pm_app_handle_command(&app, PM_CMD_POWER_CTRL, on, 3u) ==
                  RM_ERR_STATE,
              "comm-loss ON refused");
        check(pm_output_state(&app.output, PM_OUT_CHASSIS) == 0u,
              "comm-loss ON leaves pin off");
        mock_pm_hal_advance(&mock, 10u);
        check(pm_app_handle_command(&app, PM_CMD_ADDR_1500, &zero, 1u) ==
                  RM_OK,
              "comm-loss heartbeat clears");
        check(!app.protection.comm_lost, "comm restored");
        check(pm_app_handle_command(&app, PM_CMD_POWER_CTRL, on, 3u) == RM_OK,
              "post-heartbeat ON accepted");
        check(pm_output_state(&app.output, PM_OUT_CHASSIS) == 1u,
              "post-heartbeat ON drives pin");
        check(pm_output_set(&app.output, PM_OUT_CHASSIS, PM_OUT_OFF) == RM_OK,
              "post-heartbeat ON cleanup");
    }

    /* Valid command feeds the watchdog at the receive time. */
    {
        uint8_t zero = 0u;
        mock_pm_hal_advance(&mock, 10u);
        check(pm_app_handle_command(&app, PM_CMD_ADDR_1500, &zero, 1u) ==
                  RM_OK,
              "rx valid command");
        check(app.protection.last_rx_ms == mock.now_ms, "rx timestamp");
        check(pm_app_handle_command(&app, 0xFFFFu, NULL, 0u) != RM_OK,
              "rx invalid command rejected");
        check(app.protection.last_rx_ms == mock.now_ms,
              "invalid command does not feed");
    }

    /* Slow latch with a failing GPIO off must be retried until confirmed. */
    {
        check(pm_protection_configure(&app.protection, 0u, 1, 0) == RM_OK,
              "latch configure");
        mock.fail_gpio = true;
        check(pm_output_set(&app.output, PM_OUT_CHASSIS, PM_OUT_ON) != RM_OK,
              "output on fails while injected");
        app.output.state[0] = 1u;
        check(pm_protection_step(&app.protection, 0u, 100.0f, 100.0f, 100u) ==
                  RM_ERR_IO,
              "latch off failure propagated");
        mock.fail_gpio = false;
        check(pm_protection_step(&app.protection, 0u, 0.0f, 0.0f, 100u) ==
                  RM_ERR_STATE,
              "latch retry off");
        check(pm_output_state(&app.output, PM_OUT_CHASSIS) == 0u,
              "latch output confirmed off");
    }

    /* R02: a heartbeat sampled at t=10 and polled at t=3010 must expire; a
     * non-heartbeat command must not move last_rx_ms. */
    {
        uint8_t zero = 0u;
        check(pm_output_set(&app.output, PM_OUT_CHASSIS, PM_OUT_ON) == RM_OK,
              "heartbeat output on");
        check(pm_app_handle_command(&app, PM_CMD_ADDR_1500, &zero, 1u) == RM_OK,
              "heartbeat accepted");
        check(app.protection.last_rx_ms == mock.now_ms, "heartbeat timestamp");
        check(pm_app_poll(&app, mock.now_ms + 3000u) == RM_ERR_TIMEOUT,
              "delayed poll expires heartbeat");
        check(app.protection.comm_lost, "delayed poll comm_lost");

        check(pm_app_handle_command(&app, PM_CMD_ADDR_1500, &zero, 1u) == RM_OK,
              "heartbeat accepted 2");
        check(pm_app_handle_command(&app, PM_CMD_DEVICE_INFO, NULL, 0u) == RM_OK,
              "0x80 query ok");
        check(pm_app_poll(&app, mock.now_ms + 3000u) == RM_ERR_TIMEOUT,
              "0x80 does not feed watchdog");

        /* The 0x1500 heartbeat check uses the sender type, not the local
         * destination type. */
        {
            uint32_t before = app.protection.last_rx_ms;
            check(pm_commands_dispatch_frame(&app.commands, (rm_addr_t){2u, 0u},
                                             PM_CMD_ADDR_1500, &zero, 1u) ==
                      RM_OK,
                  "wrong-source heartbeat rejected as feed");
            check(app.protection.last_rx_ms == before,
                  "wrong-source heartbeat does not feed");
            mock_pm_hal_advance(&mock, 5u);
            check(pm_commands_dispatch_frame(&app.commands, PM_MC_ADDR,
                                             PM_CMD_ADDR_1500, &zero, 1u) ==
                      RM_OK,
                  "right-source heartbeat accepted");
            check(app.protection.last_rx_ms == mock.now_ms,
                  "right-source heartbeat timestamp");
        }
    }

    /* R03: one failed shutdown must not stop the other two channels, and the
     * pending write must be retried until the pin is actually low. */
    {
        unsigned ch;
        uint8_t zero = 0u;

        (void)pm_app_handle_command(&app, PM_CMD_ADDR_1500, &zero, 1u);
        for (ch = 0u; ch < PM_POWER_CHANNELS; ++ch) {
            check(pm_protection_configure(&app.protection, ch, 1, 0) == RM_OK,
                  "cross-channel configure");
            (void)pm_protection_clear(&app.protection, ch);
            pm_power_sample_clear_latch(&app.power, ch);
        }
        check(pm_output_set(&app.output, PM_OUT_ALL, PM_OUT_ON) == RM_OK,
              "cross-channel outputs on");
        mock.fail_gpio_mask = (uint16_t)(1u << PM_GPIO_PIN_B0);
        check(pm_app_on_adc(&app, adc, PM_ADC_CHANNELS, 100u) == RM_ERR_IO,
              "cross-channel first error");
        check(mock.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B0] == true,
              "failed channel still high");
        check(mock.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B1] == false,
              "second channel off");
        check(mock.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B2] == false,
              "third channel off");
        mock.fail_gpio_mask = 0u;
        check(pm_app_poll(&app, mock.now_ms) == RM_OK,
              "pending shutdown retry");
        check(mock.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B0] == false,
              "failed channel retried off");
    }

    /* R13: A5 0x0305 validates the original 10-byte payload, then prepends
     * its 2-byte id for the 0x1800 forward. */
    {
        uint8_t a5_frame[PM_A5_MAX_FRAME];
        uint8_t a5_payload[10] = {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u};
        size_t total;
        size_t before = mock.frame_count;

        {
            uint8_t addr[2] = {7u, 0u};
            uint8_t p1204[4] = {0u, 0u, 0u, 0u};

            check(pm_commands_dispatch(&app.commands, 0x0004u, addr, 2u) ==
                      RM_OK,
                  "0x0004 accepted");
            check(app.commands.state.robot_type == 7u, "0x0004 sets mode");
            check(pm_commands_dispatch(&app.commands, PM_CMD_PARAM_1204,
                                       p1204, 4u) == RM_OK,
                  "0x1204 accepted");
            check(app.commands.state.robot_type == 7u,
                  "0x1204 does not set mode");
        }
        mock_pm_hal_advance(&mock, 100u);
        before = mock.frame_count;
        {
            uint32_t rx_before = app.protection.last_rx_ms;

            total = pm_a5_encode(a5_frame, sizeof(a5_frame), 0x0305u,
                                 a5_payload, sizeof(a5_payload), 1u);
            check(total > 0u, "a5 0x305 encode");
            for (size_t k = 0u; k < total; ++k) {
                (void)pm_app_handle_a5_byte(&app, a5_frame[k]);
            }
            check(app.protection.last_rx_ms == rx_before,
                  "a5 forwarding does not feed watchdog");
        }
        check(mock.frame_count == before + 1u, "a5 0x305 forwarded");
        check(mock.frames[before].cmd == 0x1800u, "a5 0x305 cmd");
        check(mock.frames[before].len == 12u, "a5 0x305 length");
        check(mock.frames[before].data[0] == 0x05u &&
                  mock.frames[before].data[1] == 0x03u,
              "a5 0x305 inner id");
        check(mock.frames[before].data[2] == 0u, "a5 0x305 payload");

        /* 0x0301 uses the device mode, not the payload first byte. */
        a5_payload[0] = 0u;
        a5_payload[1] = 0xAAu;
        a5_payload[2] = 0xBBu;
        before = mock.frame_count;
        mock_pm_hal_advance(&mock, 1100u);
        total = pm_a5_encode(a5_frame, sizeof(a5_frame), 0x0301u, a5_payload, 3u, 2u);
        for (size_t k = 0u; k < total; ++k) {
            (void)pm_app_handle_a5_byte(&app, a5_frame[k]);
        }
        check(mock.frame_count == before + 1u, "a5 0x301 forwarded");
        check(mock.frames[before].len == 5u, "a5 0x301 length");
        check(mock.frames[before].data[0] == 0x01u &&
                  mock.frames[before].data[1] == 0x03u &&
                  mock.frames[before].data[2] == 0u,
              "a5 0x301 inner id and payload");

        /* 0x0103 accepts only after 100 ms have elapsed. */
        {
            pm_a5_frame_t a5f;
            uint8_t one = 0x42u;

            memset(&a5f, 0, sizeof(a5f));
            a5f.id = 0x0103u;
            a5f.len = 1u;
            a5f.payload = &one;
            app.commands.state.last_103_ms = mock.now_ms - 100u;
            check(pm_commands_a5_dispatch(&app.commands, &a5f) ==
                      RM_ERR_BUSY,
                  "a5 0x103 boundary busy");
            mock_pm_hal_advance(&mock, 1u);
            before = mock.frame_count;
            check(pm_commands_a5_dispatch(&app.commands, &a5f) == RM_OK,
                  "a5 0x103 after boundary");
            check(mock.frames[before].len == 3u, "a5 0x103 forwarded length");
        }
    }

    /* R03: a fast-protection shutdown failure is retried by poll(), not only
     * by a subsequent ADC frame. */
    {
        uint8_t zero = 0u;

        (void)pm_app_handle_command(&app, PM_CMD_ADDR_1500, &zero, 1u);
        check(pm_output_set(&app.output, PM_OUT_CHASSIS, PM_OUT_ON) == RM_OK,
              "fast retry output on");
        pm_power_sample_clear_latch(&app.power, 0u);
        check(pm_power_sample_set_overcurrent(&app.power, 0u, 0.0f, 0.0f,
                                              1.0f) == RM_OK,
              "fast retry threshold");
        mock.fail_gpio_mask = (uint16_t)(1u << PM_GPIO_PIN_B0);
        check(pm_app_on_adc(&app, adc, PM_ADC_CHANNELS, 100u) == RM_ERR_IO,
              "fast retry first failure");
        mock.fail_gpio_mask = 0u;
        check(pm_app_poll(&app, mock.now_ms) == RM_OK, "fast retry poll");
        check(mock.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B0] == false,
              "fast retry confirmed off");
    }

    /* A failed recovery ON must not clear a short/latch. */
    {
        uint8_t on[3] = {PM_OUT_ON, 0u, 0u};

        check(pm_protection_handle_short(&app.protection, PM_EXTI_CHASSIS) ==
                  RM_OK,
              "recovery short latch");
        mock.fail_gpio_mask = (uint16_t)(1u << PM_GPIO_PIN_B0);
        check(pm_commands_dispatch(&app.commands, PM_CMD_POWER_CTRL, on, 3u) ==
                  RM_ERR_IO,
              "failed recovery ON");
        check(pm_protection_is_latched(&app.protection, 0u) &&
                  pm_protection_is_shorted(&app.protection, 0u),
              "failed ON keeps latch");
        mock.fail_gpio_mask = 0u;
        check(pm_commands_dispatch(&app.commands, PM_CMD_POWER_CTRL, on, 3u) ==
                  RM_OK,
              "successful recovery ON");
        check(!pm_protection_is_latched(&app.protection, 0u) &&
                  !pm_protection_is_shorted(&app.protection, 0u),
              "successful ON clears latch");
    }

    /* A HAL without IRQ hooks is refused only after the safe levels are
     * actually driven. */
    {
        mock_pm_hal_t m3;
        pm_app_t a3;
        pm_hal_ops_t ops;
        pm_hal_t hal;
        const pm_hal_t *base;

        mock_pm_hal_init(&m3);
        m3.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B0] = true;
        m3.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B1] = true;
        m3.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B2] = true;
        m3.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B10] = false;
        base = mock_pm_hal_ops(&m3);
        ops = *base->ops;
        ops.irq_save = NULL;
        ops.irq_restore = NULL;
        hal.ops = &ops;
        hal.user = base->user;
        pm_app_init(&a3, &hal);
        check(pm_app_start(&a3) == RM_ERR_UNSUPPORTED,
              "missing IRQ hooks refused");
        check(!m3.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B0] &&
                  !m3.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B1] &&
                  !m3.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B2] &&
                  m3.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B10],
              "missing-hook refusal leaves safe levels");
    }

    /* A short that arrives while an ON command is executing must survive the
     * command's own latch-clear step. */
    {
        uint8_t on[3] = {PM_OUT_ON, 0u, 0u};
        uint8_t zero = 0u;

        (void)pm_app_handle_command(&app, PM_CMD_ADDR_1500, &zero, 1u);
        (void)pm_protection_clear(&app.protection, 0u);
        (void)pm_output_set(&app.output, PM_OUT_CHASSIS, PM_OUT_OFF);
        g_race_app = &app;
        g_race_done = false;
        mock.gpio_write_hook = race_short_hook;
        mock.gpio_write_user = &mock;
        check(pm_commands_dispatch(&app.commands, PM_CMD_POWER_CTRL, on, 3u) ==
                  RM_OK,
              "race ON returns ok");
        mock.gpio_write_hook = NULL;
        check(pm_protection_is_shorted(&app.protection, 0u) &&
                  pm_protection_is_latched(&app.protection, 0u),
              "race short survives ON");
        check(mock.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B0] == true,
              "race short pin high before retry");
        mock.fail_gpio_mask = 0u;
        check(pm_app_poll(&app, mock.now_ms) == RM_OK, "race poll retry");
        check(mock.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B0] == false,
              "race poll turns pin off");
        g_race_app = NULL;
    }

    /* A new edge arriving while the ON command drives the pin must not be
     * cleared by the recovery transaction. */
    {
        uint8_t on[3] = {PM_OUT_ON, 0u, 0u};

        (void)pm_protection_clear(&app.protection, 0u);
        (void)pm_output_set(&app.output, PM_OUT_CHASSIS, PM_OUT_OFF);
        mock.exti = 0u;
        g_race_app = &app;
        g_race_done = false;
        mock.gpio_write_hook = race_edge_hook;
        mock.gpio_write_user = &mock;
        check(pm_commands_dispatch(&app.commands, PM_CMD_POWER_CTRL, on, 3u) ==
                  RM_ERR_STATE,
              "edge during ON reported");
        mock.gpio_write_hook = NULL;
        check(pm_protection_is_shorted(&app.protection, 0u) &&
                  pm_protection_is_latched(&app.protection, 0u),
              "edge during ON latched");
        check(mock.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B0] == false,
              "edge during ON leaves pin off");
        g_race_app = NULL;
        (void)pm_protection_clear(&app.protection, 0u);
        mock.exti = 0u;
    }

    /* A persistent active-low short level (no new edge) must also block an
     * ON; checking only EXTI pending would clear it and turn the pin on. */
    {
        uint8_t on[3] = {PM_OUT_ON, 0u, 0u};

        (void)pm_protection_clear(&app.protection, 0u);
        (void)pm_output_set(&app.output, PM_OUT_CHASSIS, PM_OUT_OFF);
        mock.exti = 0u;
        mock.gpio[PM_GPIO_PORT_B - 1u][14u] = false;
        g_saw_on = false;
        mock.gpio_write_hook = saw_on_hook;
        mock.gpio_write_user = &mock;
        check(pm_commands_dispatch(&app.commands, PM_CMD_POWER_CTRL, on, 3u) ==
                  RM_ERR_STATE,
              "persistent short level blocks ON");
        mock.gpio_write_hook = NULL;
        check(!g_saw_on, "persistent short level never drives pin high");
        check(pm_protection_is_shorted(&app.protection, 0u) &&
                  pm_protection_is_latched(&app.protection, 0u),
              "persistent short level latched");
        check(mock.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B0] == false,
              "persistent short level leaves pin off");
        mock.gpio[PM_GPIO_PORT_B - 1u][14u] = true;
        (void)pm_protection_clear(&app.protection, 0u);
    }

    /* A successful OFF write with a high readback is still a failure. */
    {
        check(pm_output_set(&app.output, PM_OUT_CHASSIS, PM_OUT_ON) == RM_OK,
              "readback setup on");
        mock.readback_high_mask = (uint16_t)(1u << PM_GPIO_PIN_B0);
        check(pm_output_set(&app.output, PM_OUT_CHASSIS, PM_OUT_OFF) ==
                  RM_ERR_IO,
              "off readback mismatch fails");
        check(pm_output_state(&app.output, PM_OUT_CHASSIS) == 1u,
              "off mismatch reports high");
        mock.readback_high_mask = 0u;
        check(pm_output_set(&app.output, PM_OUT_CHASSIS, PM_OUT_OFF) == RM_OK,
              "off after readback clear");
    }

    /* 0x1803 reports the actual pin, not a stale software shadow. */
    {
        size_t before = mock.frame_count;

        app.output.state[1] = 1u; /* simulate stale shadow */
        mock.gpio[PM_GPIO_PORT_B - 1u][PM_GPIO_PIN_B1] = false;
        check(pm_commands_send_1803(&app.commands) == RM_OK,
              "pm 0x1803 actual state");
        check(mock.frame_count == before + 1u, "pm 0x1803 emitted");
        check(mock.frames[before].data[1] == 1u,
              "pm 0x1803 reports low pin");

        app.commands.state.status_pending = 1u;
        mock.fail_gpio_read = true;
        check(pm_commands_send_1803(&app.commands) == RM_ERR_IO,
              "pm 0x1803 read failure fails");
        check(app.commands.state.status_pending == 1u,
              "pm 0x1803 read failure keeps pending");
        mock.fail_gpio_read = false;
        check(pm_commands_send_1803(&app.commands) == RM_OK,
              "pm 0x1803 retry after read");
        check(app.commands.state.status_pending == 0u,
              "pm 0x1803 retry clears pending");
    }

    /* R12: 0x1805 follows 50 ADC scans, not wall-clock time. */
    {
        size_t before = mock.frame_count;
        size_t k;
        int found = 0;

        app.sample_ticks = 0u;
        for (k = 0u; k < 49u; ++k) {
            (void)pm_app_on_adc(&app, adc, PM_ADC_CHANNELS, 2u);
        }
        (void)pm_app_on_adc(&app, adc, PM_ADC_CHANNELS - 1u, 2u);
        for (k = before; k < mock.frame_count; ++k) {
            if (mock.frames[k].cmd == 0x1805u) {
                found = 1;
            }
        }
        check(!found, "pm 0x1805 ignores short scan");
        (void)pm_app_on_adc(&app, adc, PM_ADC_CHANNELS, 2u);
        found = 0;
        for (k = before; k < mock.frame_count; ++k) {
            if (mock.frames[k].cmd == 0x1805u) {
                found = 1;
            }
        }
        check(found, "pm 0x1805 sample trigger");
    }

    /* R12: an extension CAN event must drive a 17-byte 0x1807 report. */
    {
        uint8_t data[8] = {0x10u, 0x20u, 0x30u, 0x40u,
                           0x50u, 0x60u, 0x70u, 0x80u};
        size_t before = mock.frame_count;

        check(pm_can_motor_rx(&app.can, PM_CAN_BUS_2, 0x090C0000u, true, data, 8u) ==
                  RM_OK,
              "extcan rx");
        check(pm_can_motor_rx(&app.can, PM_CAN_BUS_2, 0x090C0001u, true, data, 5u) ==
                  RM_OK,
              "extcan rx short");
        check(pm_app_poll(&app, mock.now_ms) == RM_OK, "extcan poll");
        check(mock.frame_count > before, "extcan report emitted");
        {
            const mock_pm_frame_t *reports[4];
            size_t n = 0u;
            size_t k;

            for (k = before; (k < mock.frame_count) && (n < 4u); ++k) {
                if (mock.frames[k].cmd == 0x1807u) {
                    reports[n++] = &mock.frames[k];
                }
            }
            check(n == 2u, "extcan reports both events");
            check(n >= 2u && reports[0]->len == 17u &&
                      rm_get_le32(&reports[0]->data[0]) == 0u &&
                      rm_get_le32(&reports[0]->data[4]) == 0x090C0000u &&
                      reports[0]->data[8] == 8u &&
                      reports[0]->data[9] == 0x10u,
                  "extcan first event intact");
            check(n >= 2u && rm_get_le32(&reports[1]->data[0]) == 0u &&
                      rm_get_le32(&reports[1]->data[4]) == 0x090C0001u &&
                      reports[1]->data[8] == 5u &&
                      reports[1]->data[9] == 0x10u,
                  "extcan second event isolated");
        }
    }

    /* Every ADC DMA frame goes through the fast protection path; only the
     * blocking 0x1805 uplink is deferred to poll. */
    {
        uint16_t hot[PM_ADC_CHANNELS] = {0u};
        uint16_t quiet[PM_ADC_CHANNELS] = {0u};
        pm_power_calib_t cal = app.power.cal[0];
        size_t before;
        size_t k;
        int found = 0;

        cal.current_scale = 1.0f;
        cal.current_bias = 0.0f;
        cal.big_current_scale = 1.0f;
        cal.big_current_bias = 0.0f;
        (void)pm_power_sample_set_calib(&app.power, 0u, &cal);
        (void)pm_power_sample_set_overcurrent(&app.power, 0u, 0.0f, 0.0f,
                                              1.0f);
        pm_power_sample_clear_latch(&app.power, 0u);
        (void)pm_protection_clear(&app.protection, 0u);
        app.protection.comm_lost = false;
        (void)pm_output_set(&app.output, PM_OUT_CHASSIS, PM_OUT_ON);

        hot[6] = 4095u;
        check(pm_app_on_adc_isr(&app, hot, PM_ADC_CHANNELS, 2u) == RM_OK,
              "isr adc accepted");
        check(pm_power_sample_is_latched(&app.power, 0u),
              "isr fast overcurrent latches");
        check(pm_output_state(&app.output, PM_OUT_CHASSIS) == 0u,
              "isr fast overcurrent pin off");

        app.isr_ticks = 0u;
        app.report_pending = 0u;
        before = mock.frame_count;
        for (k = 0u; k < 50u; ++k) {
            (void)pm_app_on_adc_isr(&app, quiet, PM_ADC_CHANNELS, 2u);
        }
        check(app.report_pending != 0u, "isr defers 0x1805");
        for (k = before; k < mock.frame_count; ++k) {
            if (mock.frames[k].cmd == 0x1805u) {
                found = 1;
            }
        }
        check(!found, "isr does not block on 0x1805");
        (void)pm_app_poll(&app, mock.now_ms);
        found = 0;
        for (k = before; k < mock.frame_count; ++k) {
            if (mock.frames[k].cmd == 0x1805u) {
                found = 1;
            }
        }
        check(found, "poll emits deferred 0x1805");
    }

    printf("pm_app: %s (frames=%zu)\n", failures == 0 ? "PASS" : "FAIL",
           mock.frame_count);
    return failures == 0 ? 0 : 1;
}
