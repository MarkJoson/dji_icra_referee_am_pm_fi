#include "pm/pm_app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "rm/core/endian.h"

static void pm_app_note_rx(pm_app_t *app)
{
    /* Record the receive instant here; poll() only checks the deadline. */
    (void)pm_protection_comm_tick(&app->protection,
                                  pm_hal_now_ms(app->hal), true);
    /* A valid heartbeat ends the current loss episode immediately.  Reset
     * the poll-side edge latch too, so a loss that starts and ends between
     * two polls still produces a fresh 0x1803 on the next one. */
    app->comm_lost_prev = app->protection.comm_lost;
}

static void pm_app_rx_notify(void *user)
{
    pm_app_note_rx((pm_app_t *)user);
}

void pm_app_init(pm_app_t *app, const pm_hal_t *hal)
{
    memset(app, 0, sizeof(*app));
    app->hal = hal;
}

rm_err_t pm_app_start(pm_app_t *app)
{
    rm_err_t rc;
    rm_err_t load_rc;

    if ((app == NULL) || (app->hal == NULL)) {
        return RM_ERR_PARAM;
    }
    app->initialized = false;
    pm_params_init(&app->params, app->hal, 1u, 0x14u);

    /* Drive the safe output levels before the first storage access and before
     * rejecting a HAL without critical-section hooks, so even the refusal path
     * leaves the protected pins off. */
    rc = pm_output_init(&app->output, app->hal);
    if (rc != RM_OK) {
        return rc;
    }
    if (!pm_hal_irq_available(app->hal)) {
        return RM_ERR_UNSUPPORTED;
    }

    load_rc = pm_params_load_all(&app->params);
    /* Each failed key already keeps its default in RAM; do not discard values
     * that other keys loaded successfully. */
    pm_power_sample_init(&app->power, app->hal, &app->output);
    pm_protection_init(&app->protection, app->hal, &app->output);
    pm_can_motor_init(&app->can, app->hal);
    pm_autotest_init(&app->autotest, app->hal);
    pm_commands_init(&app->commands, app->hal, &app->power, &app->protection,
                     &app->output, &app->can, &app->params, &app->shell,
                     &app->autotest);
    app->commands.rx_notify = pm_app_rx_notify;
    app->commands.rx_user = app;
    pm_shell_init(&app->shell, app->hal, &app->commands);
    pm_a5_parser_init(&app->a5);
    pm_a5_parser_set_crc16_seed(&app->a5, PM_A5_CRC16_SEED);

    /* Apply the persisted calibration/thresholds to the live objects. */
    for (unsigned ch = 0u; ch < PM_POWER_CHANNELS; ++ch) {
        (void)pm_power_sample_set_calib(&app->power, ch, &app->params.cal[ch]);
        (void)pm_protection_configure(
            &app->protection, ch,
            (int16_t)pm_power_auto_param(&app->params.power_auto, ch * 2u),
            (int16_t)pm_power_auto_param(&app->params.power_auto, ch * 2u + 1u));
    }

    app->last_values_ms = 0u;
    app->last_heartbeat_ms = 0u;
    app->comm_seen = false;
    /* A missing key is a normal first boot; a short/I/O read is a startup
     * failure.  Leave initialized=false so poll and commands cannot run with
     * unverified calibration. */
    if ((load_rc != RM_OK) && (load_rc != RM_ERR_NOT_FOUND)) {
        return load_rc;
    }
    app->initialized = true;
    return RM_OK;
}

rm_err_t pm_app_poll(pm_app_t *app, uint32_t now_ms)
{
    rm_err_t rc = RM_OK;
    rm_err_t one;

    if ((app == NULL) || (!app->initialized)) {
        return RM_ERR_STATE;
    }

    /* Debug records are delivered one at a time when a consumer is bound. */
    if (app->commands.debug_consumer != NULL) {
        (void)pm_commands_debug_drain(&app->commands);
    }

    /* Complete retries before publishing 0x1803 so the status byte is the
     * final pin level, not the pre-retry "on". */
    one = pm_power_sample_retry_pending(&app->power);
    if ((one != RM_OK) && (rc == RM_OK)) {
        rc = one;
    }
    one = pm_protection_retry_pending(&app->protection);
    if ((one != RM_OK) && (rc == RM_OK)) {
        rc = one;
    }
    if ((app->protection.off_changed != 0u) ||
        (app->power.off_changed != 0u)) {
        app->protection.off_changed = 0u;
        app->power.off_changed = 0u;
        pm_commands_request_status(&app->commands);
    }
    if (app->commands.state.status_pending != 0u) {
        one = pm_commands_send_1803(&app->commands);
        if ((one != RM_OK) && (rc == RM_OK)) {
            rc = one;
        }
    }
    if (app->report_pending != 0u) {
        uint32_t irq = 0u;
        bool held = pm_hal_irq_available(app->hal);

        if (held) {
            irq = pm_hal_irq_save(app->hal);
        }
        if (app->report_pending != 0u) {
            --app->report_pending; /* do not overwrite a newer ISR event */
        }
        if (held) {
            pm_hal_irq_restore(app->hal, irq);
        }
        one = pm_commands_send_1805(&app->commands);
        if ((one != RM_OK) && (rc == RM_OK)) {
            rc = one;
        }
    }
    one = pm_can_motor_flush(&app->can, 1u);
    if ((one != RM_OK) && (rc == RM_OK)) {
        rc = one;
    }
    one = pm_can_motor_flush(&app->can, 2u);
    if ((one != RM_OK) && (rc == RM_OK)) {
        rc = one;
    }
    {
        pm_can_event_t event;

        while (pm_can_motor_peek_event(&app->can, &event)) {
            uint8_t payload[PM_CMD_EXT_CAN_LEN] = {0u};

            rm_put_le32(&payload[4], event.id);
            payload[8] = event.len;
            (void)memcpy(&payload[9], event.data, sizeof(event.data));
            one = pm_commands_send_1807(&app->commands, payload,
                                        sizeof(payload));
            if (one != RM_OK) {
                if (rc == RM_OK) {
                    rc = one;
                }
                break;
            }
            (void)pm_can_motor_pop_event(&app->can);
        }
    }
    /* Only the receive path updates last_rx_ms; a delayed poll must not turn
     * an already stale heartbeat into a fresh one. */
    one = pm_protection_comm_tick(&app->protection, now_ms, false);
    if ((one != RM_OK) && (rc == RM_OK)) {
        rc = one;
    }
    if (app->protection.comm_lost && !app->comm_lost_prev) {
        pm_commands_request_status(&app->commands);
    }
    app->comm_lost_prev = app->protection.comm_lost;
    if ((now_ms - app->last_heartbeat_ms) >= 500u) {
        uint8_t status = 0u;
        unsigned ch;

        for (ch = 0u; ch < PM_POWER_CHANNELS; ++ch) {
            if (pm_protection_is_latched(&app->protection, ch) ||
                pm_protection_is_shorted(&app->protection, ch) ||
                pm_power_sample_is_latched(&app->power, ch)) {
                status = (uint8_t)(0x60u + ch); /* chassis/gimbal/shooter */
                break; /* lowest channel has priority */
            }
        }
        if (app->protection.comm_lost) {
            status = 0x66u;
        }
        app->last_heartbeat_ms = now_ms;
        one = pm_hal_frame_send(app->hal, PM_MC_ADDR, PM_CMD_ADDR_1500,
                                &status, 1u);
        if ((one != RM_OK) && (rc == RM_OK)) {
            rc = one;
        }
    }
    /* Shell communication self-test: each due period sends `length` bytes on
     * the half-duplex test transport and records whether they echoed. */
    if ((app->autotest.times != 0u) &&
        (app->autotest.seq < app->autotest.times) &&
        (app->autotest.comm_pending ||
         ((uint32_t)(now_ms - app->autotest.comm_last_ms) >=
          (uint32_t)app->autotest.period_ms))) {
        uint8_t tx[0x200];
        uint8_t rx[0x200];
        size_t rx_len = 0u;
        size_t len = (size_t)app->autotest.length;
        size_t i;
        rm_err_t xrc;

        if (len > sizeof(tx)) {
            len = sizeof(tx);
        }
        for (i = 0u; i < len; ++i) {
            tx[i] = (uint8_t)(i + (size_t)app->autotest.seq);
        }
        xrc = pm_hal_test_exchange(app->hal, tx, len, rx, sizeof(rx),
                                   &rx_len, PM_AUTOTEST_INTERVAL_MS);
        (void)pm_autotest_comm_step(
            &app->autotest,
            (xrc == RM_OK) && (rx_len == len) &&
                (memcmp(rx, tx, len) == 0));
        app->autotest.comm_pending = false;
        app->autotest.comm_last_ms = pm_hal_now_ms(app->hal);
    }
    app->comm_seen = false;
    return rc;
}

static rm_err_t pm_app_adc_fast(pm_app_t *app, const uint16_t *samples,
                                size_t count, uint32_t period_ms)
{
    unsigned ch;
    rm_err_t rc;
    rm_err_t one;

    if ((app == NULL) || (samples == NULL) || (!app->initialized)) {
        return RM_ERR_PARAM;
    }
    if (count < PM_ADC_CHANNELS) {
        return RM_ERR_LEN;
    }
    rc = pm_power_sample_update(&app->power, samples, count);
    for (ch = 0u; ch < PM_POWER_CHANNELS; ++ch) {
        const float *values = pm_power_sample_values(&app->power);

        if (values == NULL) {
            continue;
        }
        one = pm_protection_step(&app->protection, ch,
                                 values[ch * 3u + 1u],
                                 values[ch * 3u], period_ms);
        if ((one != RM_OK) && (one != RM_ERR_STATE) && (rc == RM_OK)) {
            rc = one;
        }
    }
    {
        uint8_t mask = 0u;

        for (ch = 0u; ch < PM_POWER_CHANNELS; ++ch) {
            if (pm_protection_is_latched(&app->protection, ch) ||
                pm_power_sample_is_latched(&app->power, ch)) {
                mask |= (uint8_t)(1u << ch);
            }
        }
        if (mask != app->latched_mask) {
            app->latched_mask = mask;
            pm_commands_request_status(&app->commands);
        }
    }
    if ((app->protection.off_changed != 0u) ||
        (app->power.off_changed != 0u)) {
        app->protection.off_changed = 0u;
        app->power.off_changed = 0u;
        pm_commands_request_status(&app->commands);
    }
    return rc;
}

rm_err_t pm_app_on_adc(pm_app_t *app, const uint16_t *samples, size_t count,
                       uint32_t period_ms)
{
    rm_err_t rc = pm_app_adc_fast(app, samples, count, period_ms);

    /* 0x1805 is driven by 50 complete ADC scans (about 100 ms at the 2-tick
     * loop), not by wall-clock time or short buffers. */
    if ((rc != RM_ERR_PARAM) && (rc != RM_ERR_LEN) &&
        (count >= PM_ADC_CHANNELS) && (++app->sample_ticks >= 50u)) {
        rm_err_t one;

        app->sample_ticks = 0u;
        one = pm_commands_send_1805(&app->commands);
        if ((one != RM_OK) && (rc == RM_OK)) {
            rc = one;
        }
    }
    return rc;
}

rm_err_t pm_app_on_adc_isr(pm_app_t *app, const uint16_t *samples,
                           size_t count, uint32_t period_ms)
{
    rm_err_t rc = pm_app_adc_fast(app, samples, count, period_ms);

    if ((rc != RM_ERR_PARAM) && (rc != RM_ERR_LEN) &&
        (count >= PM_ADC_CHANNELS)) {
        /* Defer the blocking 0x1805 uplink to pm_app_poll; counting every
         * complete frame here preserves the 50-scan cadence. */
        if (++app->isr_ticks >= 50u) {
            app->isr_ticks = 0u;
            if (app->report_pending < 0xFFu) {
                ++app->report_pending;
            }
        }
    }
    return rc;
}

rm_err_t pm_app_handle_command(pm_app_t *app, uint16_t cmd,
                               const uint8_t *payload, size_t len)
{
    if ((app == NULL) || (!app->initialized)) {
        return RM_ERR_STATE;
    }
    return pm_commands_dispatch(&app->commands, cmd, payload, len);
}

rm_err_t pm_app_handle_a5_byte(pm_app_t *app, uint8_t byte)
{
    pm_a5_frame_t frame;
    int rc;

    if ((app == NULL) || (!app->initialized)) {
        return RM_ERR_STATE;
    }
    rc = pm_a5_parse_byte(&app->a5, byte, &frame);
    if (rc == PM_A5_COMPLETE) {
        /* A5 business forwarding is not a heartbeat; only a valid 0x1500
         * A/B message may refresh the communication watchdog. */
        return pm_commands_a5_dispatch(&app->commands, &frame);
    }
    if (rc == PM_A5_PARSE_ERROR) {
        pm_app_reset_a5(app);
        return RM_ERR_CRC;
    }
    return RM_OK;
}

void pm_app_reset_a5(pm_app_t *app)
{
    if (app == NULL) {
        return;
    }
    pm_a5_parser_init(&app->a5);
    pm_a5_parser_set_crc16_seed(&app->a5, PM_A5_CRC16_SEED);
}

rm_err_t pm_app_handle_short(pm_app_t *app, uint16_t line)
{
    rm_err_t rc;

    if ((app == NULL) || (!app->initialized)) {
        return RM_ERR_STATE;
    }
    rc = pm_protection_handle_short(&app->protection, line);
    pm_commands_request_status(&app->commands);
    return rc;
}
