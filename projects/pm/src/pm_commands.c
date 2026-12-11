#include "pm/pm_commands.h"

#include <stdio.h>
#include <string.h>

#include "pm/pm_autotest.h"
#include "rm/core/endian.h"

static rm_err_t pm_cmd_send(pm_cmd_ctx_t *ctx, uint16_t cmd, const uint8_t *payload,
                            size_t len)
{
    return pm_hal_frame_send(ctx->hal, ctx->state.receiver, cmd, payload, len);
}

static bool pm_cmd_float_ok(float value)
{
    return (value == value) && (value <= 1.0e9f) && (value >= -1.0e9f);
}

/* The POWER task watchdog queue is fed by the 0x1500 address/heartbeat
 * message (receiver 1), not by every successful command response. */
static bool pm_cmd_feeds_watchdog(uint16_t cmd, uint8_t receiver)
{
    return (cmd == PM_CMD_ADDR_1500) && (receiver == 1u);
}

static rm_err_t pm_cmd_set_address(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                    size_t len)
{
    if (len != 2u) {
        return RM_ERR_LEN;
    }
    ctx->state.robot_type = payload[0];
    ctx->state.robot_id = payload[1];
    return RM_OK;
}

static rm_err_t pm_cmd_report_handler(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                      size_t len)
{
    char text[0x100] = {0};
    uint32_t run_time;
    int written;

    (void)payload;
    if (len != 0u) {
        return RM_ERR_LEN;
    }
    if (ctx->hal != NULL) {
        uint32_t now = pm_hal_now_ms(ctx->hal);
        run_time = (ctx->state.start_ms == 0u) ? 0u : (now - ctx->state.start_ms);
    } else {
        run_time = ctx->state.run_time_ms;
    }
    written = snprintf(text, sizeof(text),
                       "Start cnt:%d, Run time %d, ShortC cnt:%d %d %d, "
                       "OverI:%d %d %d.\r\n",
                       (int)ctx->state.start_count, (int)run_time,
                       (int)pm_protection_short_count(ctx->prot, 0u),
                       (int)pm_protection_short_count(ctx->prot, 1u),
                       (int)pm_protection_short_count(ctx->prot, 2u),
                       (int)pm_protection_overcurrent_count(ctx->prot, 0u),
                       (int)pm_protection_overcurrent_count(ctx->prot, 1u),
                       (int)pm_protection_overcurrent_count(ctx->prot, 2u));
    if (written < 0) {
        return RM_ERR_IO;
    }
    if ((size_t)written >= sizeof(text)) {
        written = (int)(sizeof(text) - 1u);
    }
    return pm_cmd_send(ctx, PM_CMD_REPORT_2F, (const uint8_t *)text, sizeof(text));
}

static rm_err_t pm_cmd_factory_fg_handler(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                          size_t len)
{
    rm_err_t rc;

    if (len < 4u + PM_CHEAKIN_INFO_SIZE) {
        return RM_ERR_LEN;
    }
    if (rm_get_le32(payload) != PM_CMD_CHEAKIN_MAGIC) {
        return RM_ERR_PARAM;
    }
    if (ctx->params == NULL) {
        return RM_ERR_STATE;
    }
    rc = pm_params_set_cheakin_info(ctx->params, &payload[4]);
    if (rc != RM_OK) {
        return RM_ERR_IO;
    }
    return RM_OK;
}

static rm_err_t pm_cmd_cheakin_read_handler(pm_cmd_ctx_t *ctx,
                                            const uint8_t *payload, size_t len)
{
    uint8_t info[4u + PM_CHEAKIN_INFO_SIZE];
    rm_err_t rc;

    (void)payload;
    if (len != 0u) {
        return RM_ERR_LEN;
    }
    rm_put_le32(info, PM_CMD_CHEAKIN_MAGIC);
    if (ctx->params == NULL) {
        (void)memset(&info[4], 0, PM_CHEAKIN_INFO_SIZE);
    } else {
        rc = pm_params_get_cheakin_info(ctx->params, &info[4]);
        if (rc != RM_OK) {
            (void)memset(&info[4], 0, PM_CHEAKIN_INFO_SIZE);
        }
    }
    return pm_cmd_send(ctx, PM_CMD_CHEAKIN_REPLY, info, sizeof(info));
}

static rm_err_t pm_cmd_device_info_handler(pm_cmd_ctx_t *ctx,
                                           const uint8_t *payload, size_t len)
{
    uint8_t info[24];
    uint8_t uid[12];

    (void)payload;
    if (len != 0u) {
        return RM_ERR_LEN;
    }
    (void)memset(info, 0, sizeof(info));
    if (pm_hal_uid_read(ctx->hal, uid) == RM_OK) {
        (void)memcpy(&info[8], uid, sizeof(uid));
    }
    if (ctx->params != NULL) {
        rm_put_le32(&info[0], ctx->params->local_addr_type);
        rm_put_le32(&info[4], ctx->params->local_addr_id);
    }
    info[20] = 6u;
    info[21] = 1u;
    info[22] = 0u;
    info[23] = 10u;
    return pm_cmd_send(ctx, PM_CMD_DEVICE_INFO, info, sizeof(info));
}

static rm_err_t pm_cmd_reset_handler(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                     size_t len)
{
    (void)payload;
    if (len != 0u) {
        return RM_ERR_LEN;
    }
    return pm_hal_system_reset(ctx->hal);
}

static rm_err_t pm_cmd_loopback_handler(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                        size_t len)
{
    uint8_t copy[RM_PROTO_MAX_PAYLOAD];
    rm_addr_t peer = ctx->state.receiver;
    if (len < 28u || len > sizeof(copy) ||
        rm_get_le16(payload + 4u) > len - 28u) {
        return RM_ERR_LEN;
    }
    len = 28u + rm_get_le16(payload + 4u);
    memcpy(copy, payload, len);
    if (peer.type != 1u) {
        rm_put_le32(copy + 18u, pm_hal_now_ms(ctx->hal));
        copy[25] = peer.type;
        copy[26] = peer.id >> 5;
        copy[27] = peer.id & 31u;
        return pm_hal_frame_send(ctx->hal, PM_MC_ADDR, PM_CMD_LOOPBACK, copy, len);
    }
    if (copy[22] != 0x0fu) {
        rm_addr_t dest = {copy[22],
                           (uint8_t)(((unsigned int)copy[23] << 5) |
                                     (copy[24] & 31u))};
        rm_put_le32(copy + 14u, pm_hal_now_ms(ctx->hal));
        rm_err_t rc = pm_hal_frame_send(ctx->hal, dest, PM_CMD_LOOPBACK, copy, len);
        if (dest.type != 0xffu || rc != RM_OK) {
            return rc;
        }
        copy[25] = 0x0fu;
        copy[26] = 0u;
        copy[27] = 0u;
    }
    return pm_cmd_send(ctx, PM_CMD_LOOPBACK, copy, len);
}

static rm_err_t pm_cmd_forward_103(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                   size_t len)
{
    uint32_t now;
    rm_err_t rc;

    if (len == 0u) {
        return RM_ERR_LEN;
    }
    now = pm_hal_now_ms(ctx->hal);
    if ((now - ctx->state.last_103_ms) <= PM_CMD_FORWARD_103_MS) {
        return RM_ERR_BUSY;
    }
    ctx->state.last_103_ms = now;
    rc = pm_commands_send_1800(ctx, payload, len);
    return rc;
}

static rm_err_t pm_cmd_forward_301(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                   size_t len)
{
    uint32_t now;
    uint32_t amount;

    if (len == 0u) {
        return RM_ERR_LEN;
    }
    now = pm_hal_now_ms(ctx->hal);
    if ((now - ctx->state.last_301_ms) > PM_CMD_FORWARD_301_MS) {
        ctx->state.last_301_ms = now;
        ctx->state.budget_301 = 0u;
    }
    amount = (ctx->state.robot_type == 7u) ? PM_CMD_FORWARD_301_BUDGET_MODE7
                                : PM_CMD_FORWARD_301_BUDGET_DEFAULT;
    if (ctx->state.budget_301 >= amount) {
        return RM_ERR_BUSY;
    }
    ctx->state.budget_301 += (uint32_t)len;
    return pm_commands_send_1800(ctx, payload, len);
}

static rm_err_t pm_cmd_forward_305(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                   size_t len)
{
    uint32_t now;

    if ((len != 10u) && (len != 14u)) {
        return RM_ERR_LEN;
    }
    if (ctx->state.robot_type != 7u) {
        return RM_ERR_STATE;
    }
    now = pm_hal_now_ms(ctx->hal);
    if ((now - ctx->state.last_305_ms) <= PM_CMD_FORWARD_305_MS) {
        return RM_ERR_BUSY;
    }
    ctx->state.last_305_ms = now;
    return pm_commands_send_1800(ctx, payload, len);
}

/* A5 extension frames are validated on their original payload, then the
 * 2-byte inner CAN id is prepended for the forwarded 0x1800 frame. */
static rm_err_t pm_cmd_forward_a5(pm_cmd_ctx_t *ctx, uint16_t id,
                                  const uint8_t *payload, size_t len)
{
    uint8_t tmp[PM_A5_MAX_PAYLOAD + 2u];
    uint32_t now;
    uint32_t amount;

    if ((payload == NULL) || (len == 0u) || (len > PM_A5_MAX_PAYLOAD)) {
        return RM_ERR_LEN;
    }
    switch (id) {
    case PM_CMD_FORWARD_103:
        now = pm_hal_now_ms(ctx->hal);
        if ((now - ctx->state.last_103_ms) <= PM_CMD_FORWARD_103_MS) {
            return RM_ERR_BUSY;
        }
        ctx->state.last_103_ms = now;
        break;
    case PM_CMD_FORWARD_301:
        now = pm_hal_now_ms(ctx->hal);
        if ((now - ctx->state.last_301_ms) > PM_CMD_FORWARD_301_MS) {
            ctx->state.last_301_ms = now;
            ctx->state.budget_301 = 0u;
        }
        amount = (ctx->state.robot_type == 7u) ? PM_CMD_FORWARD_301_BUDGET_MODE7
                                    : PM_CMD_FORWARD_301_BUDGET_DEFAULT;
        if (ctx->state.budget_301 >= amount) {
            return RM_ERR_BUSY;
        }
        ctx->state.budget_301 += (uint32_t)len;
        break;
    case PM_CMD_FORWARD_305:
        if ((len != 10u) && (len != 14u)) {
            return RM_ERR_LEN;
        }
        if (ctx->state.robot_type != 7u) {
            return RM_ERR_STATE;
        }
        now = pm_hal_now_ms(ctx->hal);
        if ((now - ctx->state.last_305_ms) <= PM_CMD_FORWARD_305_MS) {
            return RM_ERR_BUSY;
        }
        ctx->state.last_305_ms = now;
        break;
    default:
        return RM_ERR_NOT_FOUND;
    }
    tmp[0] = (uint8_t)(id & 0xFFu);
    tmp[1] = (uint8_t)(id >> 8);
    (void)memcpy(&tmp[2], payload, len);
    return pm_commands_send_1800(ctx, tmp, len + 2u);
}

static rm_err_t pm_cmd_param_1200(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                  size_t len)
{
    if (len != sizeof(ctx->state.param1200)) {
        return RM_ERR_LEN;
    }
    (void)memcpy(ctx->state.param1200, payload, sizeof(ctx->state.param1200));
    ctx->state.calib_token = rm_get_le32(ctx->state.param1200);
    ctx->state.calib_token_valid = true;
    return RM_OK;
}

static rm_err_t pm_cmd_param_1204(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                  size_t len)
{
    if (len != sizeof(ctx->state.param1204)) {
        return RM_ERR_LEN;
    }
    ctx->state.param1204 = rm_get_le32(payload);
    return RM_OK;
}

static rm_err_t pm_cmd_addr_1500(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                 size_t len)
{
    (void)payload;
    if (len > 1u) {
        return RM_ERR_LEN;
    }
    ctx->state.start_count++;
    if (ctx->state.start_ms == 0u) {
        ctx->state.start_ms = pm_hal_now_ms(ctx->hal);
    }
    if (ctx->state.receiver.type == 1u) {
        (void)pm_hal_gpio_toggle(ctx->hal, PM_GPIO_PORT_D, PM_GPIO_PIN_D11);
    }
    return RM_OK;
}

static rm_err_t pm_cmd_motor_forward(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                     size_t len)
{
    if (len != sizeof(ctx->state.motor_forward)) {
        return RM_ERR_LEN;
    }
    (void)memcpy(ctx->state.motor_forward, payload,
                 sizeof(ctx->state.motor_forward));
    return RM_OK;
}

static rm_err_t pm_cmd_can_forward(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                   size_t len)
{
    uint8_t scratch[PM_A5_MAX_PAYLOAD];
    uint16_t id;
    size_t a5_len;

    if (len < 2u) {
        return RM_ERR_LEN;
    }
    a5_len = len - 2u;
    if (a5_len > PM_A5_MAX_PAYLOAD) {
        return RM_ERR_LEN;
    }
    id = rm_get_le16(payload);
    if (a5_len != 0u) {
        (void)memcpy(scratch, &payload[2], a5_len);
    }
    if (id == PM_A5_ID_CAN_FEEDBACK) {
        if ((ctx->can == NULL) || (!pm_can_motor_feedback_valid(ctx->can)) ||
            (a5_len < PM_CAN_FEEDBACK_LEN)) {
            return RM_ERR_STATE;
        }
        (void)memcpy(scratch, pm_can_motor_feedback(ctx->can),
                     PM_CAN_FEEDBACK_LEN);
    }
    return pm_a5_send(ctx->hal, id, scratch, a5_len, ctx->state.a5_seq++);
}

static uint16_t pm_cmd_exti_mask(unsigned ch)
{
    switch (ch) {
    case 0u:
        return PM_EXTI_CHASSIS;
    case 1u:
        return PM_EXTI_GIMBAL;
    case 2u:
        return PM_EXTI_SHOOTER;
    default:
        return 0u;
    }
}

static uint8_t pm_cmd_exti_pin(uint16_t mask)
{
    switch (mask) {
    case PM_EXTI_SHOOTER:
        return 12u;
    case PM_EXTI_GIMBAL:
        return 13u;
    case PM_EXTI_CHASSIS:
        return 14u;
    default:
        return 0xFFu;
    }
}

static rm_err_t pm_cmd_power_ctrl(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                  size_t len)
{
    rm_err_t rc = RM_OK;
    unsigned ch;

    if (len != PM_POWER_CHANNELS) {
        return RM_ERR_LEN;
    }
    for (ch = 0u; ch < PM_POWER_CHANNELS; ++ch) {
        uint8_t value = payload[ch];
        rm_err_t one;
        bool had_latch;
        bool had_fast;
        uint16_t exti_mask = 0u;
        uint32_t fault_seq;
        uint32_t irq_state = 0u;
        bool irq_held = false;

        if (value == 0u) {
            continue;
        }
        if ((value != PM_OUT_ON) && (value != PM_OUT_OFF)) {
            if (rc == RM_OK) {
                rc = RM_ERR_PARAM;
            }
            continue;
        }
        if (value == PM_OUT_ON) {
            if ((ctx->prot != NULL) && ctx->prot->comm_lost) {
                /* The communication watchdog already forced every channel
                 * off.  An ON without a fresh heartbeat would silently defeat
                 * that protection, so refuse until 0x1500 clears the loss. */
                if (rc == RM_OK) {
                    rc = RM_ERR_STATE;
                }
                continue;
            }
            if (!pm_hal_irq_available(ctx->hal)) {
                /* Without a real critical section the ON/short transaction
                 * cannot be made safe; refuse rather than race the EXTI. */
                if (rc == RM_OK) {
                    rc = RM_ERR_UNSUPPORTED;
                }
                continue;
            }
            irq_state = pm_hal_irq_save(ctx->hal);
            irq_held = true;
            /* Never clear EXTI pending after masking interrupts: an edge
             * that landed between the mask and the clear would be lost.
             * Any pending bit or active level seen before the write is
             * treated as a fault and refuses the ON. */
            exti_mask = pm_cmd_exti_mask(ch);
            {
                bool level_high = true;
                uint8_t exti_pin = pm_cmd_exti_pin(exti_mask);
                bool active = (exti_pin != 0xFFu) &&
                              (pm_hal_gpio_read(ctx->hal, PM_GPIO_PORT_B,
                                                exti_pin, &level_high) ==
                               RM_OK) &&
                              !level_high;

                /* A fault already present before the request must not see a
                 * single high pulse: refuse before driving the pin. */
                if (active || pm_hal_exti_pending(ctx->hal, exti_mask)) {
                    if (ctx->prot != NULL) {
                        (void)pm_protection_handle_short(ctx->prot,
                                                         exti_mask);
                    } else {
                        (void)pm_output_force_off(ctx->out, ch);
                    }
                    if (rc == RM_OK) {
                        rc = RM_ERR_STATE;
                    }
                    pm_hal_irq_restore(ctx->hal, irq_state);
                    continue;
                }
            }
        }
        had_latch = pm_protection_is_latched(ctx->prot, ch) ||
                    pm_protection_is_shorted(ctx->prot, ch);
        had_fast = pm_power_sample_is_latched(ctx->power, ch);
        fault_seq = ctx->prot->fault_seq[ch];
        one = pm_output_set(ctx->out, (uint8_t)ch, value);
        if ((one != RM_OK) && (rc == RM_OK)) {
            rc = one;
        }
        if ((value == PM_OUT_ON) && (one != RM_OK)) {
            /* A failed ON may still have left the pin high (write succeeded,
             * readback failed).  Compensate and register a retry. */
            rm_err_t off = pm_output_force_off(ctx->out, ch);

            if (off != RM_OK) {
                ctx->prot->off_pending[ch] = 1u;
            }
        }
        if ((value == PM_OUT_ON) && (one == RM_OK)) {
            bool level_high = true;
            uint8_t exti_pin = pm_cmd_exti_pin(exti_mask);
            bool active = (exti_pin != 0xFFu) &&
                          (pm_hal_gpio_read(ctx->hal, PM_GPIO_PORT_B,
                                            exti_pin, &level_high) == RM_OK) &&
                          !level_high;

            /* A persistent short level has no new edge to observe; check the
             * input pin as well as the EXTI pending bit before clearing the
             * old latch. */
            if (active || pm_hal_exti_pending(ctx->hal, exti_mask)) {
                /* A new edge landed during the ON transaction.  Keep it:
                 * register the short (which forces the pin off), leave the
                 * latch set, and do not clear the stale fault. */
                if (ctx->prot != NULL) {
                    (void)pm_protection_handle_short(ctx->prot, exti_mask);
                } else {
                    (void)pm_output_force_off(ctx->out, ch);
                }
                if (rc == RM_OK) {
                    rc = RM_ERR_STATE;
                }
            } else {
                /* Clear only the fault that existed before this ON. */
                if (had_latch &&
                    (fault_seq == ctx->prot->fault_seq[ch])) {
                    (void)pm_protection_clear(ctx->prot, ch);
                }
                if (had_fast) {
                    pm_power_sample_clear_latch(ctx->power, ch);
                }
                /* Re-arm the line for the next short; no pending bit was
                 * consumed during this transaction. */
                (void)pm_hal_exti_enable(ctx->hal, exti_mask);
            }
        }
        if (irq_held) {
            pm_hal_irq_restore(ctx->hal, irq_state);
        }
    }
    /* The POWER task emits 0x1803 on its next loop, not inside the command. */
    pm_commands_request_status(ctx);
    return rc;
}

static rm_err_t pm_cmd_thresholds(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                  size_t len)
{
    unsigned i;
    rm_err_t rc = RM_OK;
    rm_err_t one;
    float params[PM_POWER_AUTO_PARAM_COUNT];
    pm_power_auto_t old_pa;

    if (len != (PM_POWER_AUTO_PARAM_COUNT * 4u)) {
        return RM_ERR_LEN;
    }
    if ((ctx->params == NULL) || (ctx->prot == NULL)) {
        return RM_ERR_STATE;
    }
    /* Validate the complete group before touching runtime state or storage. */
    for (i = 0u; i < PM_POWER_AUTO_PARAM_COUNT; ++i) {
        params[i] = rm_get_le_f32(&payload[i * 4u]);
        if ((!pm_cmd_float_ok(params[i])) || (params[i] < 0.0f) ||
            (params[i] > 32767.0f)) {
            return RM_ERR_PARAM;
        }
    }
    for (i = 0u; i < PM_POWER_CHANNELS; ++i) {
        if (params[i * 2u] < params[(i * 2u) + 1u]) {
            return RM_ERR_PARAM;
        }
    }

    if (!pm_hal_irq_available(ctx->hal)) {
        return RM_ERR_UNSUPPORTED;
    }
    old_pa = ctx->params->power_auto;
    {
        pm_power_auto_t candidate = old_pa;

        for (i = 0u; i < PM_POWER_AUTO_PARAM_COUNT; ++i) {
            (void)pm_power_auto_set_param(&candidate, i, params[i]);
        }
        candidate.raw[PM_POWER_AUTO_DEFAULTS_OFF] = 1u;
        rc = pm_params_commit_power_auto(ctx->params, &candidate);
        if (rc != RM_OK) {
            /* Persistence failed before shared RAM or live protection changed. */
            return (rc == RM_ERR_BUSY) ? rc : RM_ERR_IO;
        }
    }
    {
        uint32_t irq = pm_hal_irq_save(ctx->hal);

        for (i = 0u; i < PM_POWER_CHANNELS; ++i) {
            one = pm_protection_configure(
                ctx->prot, i, (int16_t)params[i * 2u],
                (int16_t)params[(i * 2u) + 1u]);
            if (one != RM_OK) {
                break;
            }
        }
        pm_hal_irq_restore(ctx->hal, irq);
    }
    pm_params_release_power_auto(ctx->params);
    return one;
}

static rm_err_t pm_cmd_budget_reload(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                     size_t len)
{
    if (len != 1u) {
        return RM_ERR_LEN;
    }
    return pm_protection_reload_budget(ctx->prot, payload[0]);
}

static rm_err_t pm_cmd_threshold_one(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                     size_t len)
{
    uint8_t ch;
    float value;

    if (len != 5u) {
        return RM_ERR_LEN;
    }
    ch = payload[0];
    value = rm_get_le_f32(&payload[1]);
    if ((ch >= PM_POWER_CHANNELS) || (!pm_cmd_float_ok(value))) {
        return RM_ERR_PARAM;
    }
    return pm_protection_set_budget(ctx->prot, ch, value);
}

static rm_err_t pm_cmd_can_raw(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                               size_t len)
{
    uint16_t id;
    uint8_t data_len;
    uint8_t bus;

    if (len != 14u) {
        return RM_ERR_LEN;
    }
    id = rm_get_le16(&payload[0]);
    data_len = payload[12];
    bus = payload[13];
    if (data_len > PM_CAN_FRAME_DATA_MAX) {
        return RM_ERR_PARAM;
    }
    if (bus == 1u) {
        bus = PM_CAN_BUS_2;
    } else if (bus == 2u) {
        bus = PM_CAN_BUS_1;
    } else {
        return RM_ERR_PARAM;
    }
    if (ctx->can == NULL) {
        return pm_hal_can_send(ctx->hal, bus, id, &payload[4], data_len);
    }
    return pm_can_motor_send(ctx->can, bus, id, &payload[4], data_len);
}

static rm_err_t pm_cmd_calib_dump(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                  size_t len)
{
    uint8_t dump[PM_CMD_CALIB_DUMP_LEN];
    unsigned ch;

    (void)payload;
    if (len != 0u) {
        return RM_ERR_LEN;
    }
    (void)memset(dump, 0, sizeof(dump));
    for (ch = 0u; ch < PM_POWER_CHANNELS; ++ch) {
        float current = (ctx->prot == NULL) ? 0.0f : ctx->prot->ch[ch].current;
        float voltage = (ctx->prot == NULL) ? 0.0f : ctx->prot->ch[ch].voltage;
        float fast = (ctx->power == NULL) ? 0.0f : ctx->power->values[ch * 3u + 2u];
        float avg_i = (ctx->power == NULL) ? 0.0f : ctx->power->values[ch * 3u + 1u];
        float avg_v = (ctx->power == NULL) ? 0.0f : ctx->power->values[ch * 3u];
        float bias = (ctx->power == NULL) ? 0.0f : ctx->power->cal[ch].current_bias;
        float scale = (ctx->power == NULL) ? 0.0f : ctx->power->cal[ch].current_scale;

        rm_put_le_f32(&dump[0x00u + (ch * 4u)], current);
        rm_put_le_f32(&dump[0x0Cu + (ch * 4u)], voltage);
        rm_put_le_f32(&dump[0x18u + (ch * 4u)], fast);
        rm_put_le_f32(&dump[0x24u + (ch * 4u)], avg_i);
        rm_put_le_f32(&dump[0x30u + (ch * 4u)], avg_v);
        rm_put_le_f32(&dump[0x3Cu + (ch * 4u)], bias);
        rm_put_le_f32(&dump[0x48u + (ch * 4u)], scale);
    }
    rm_put_le32(&dump[0x54u], ctx->params == NULL ? 0u : ctx->params->factory_fg);
    if (ctx->state.calib_token_valid) {
        rm_put_le32(&dump[0x58u], ctx->state.calib_token);
    }
    return pm_cmd_send(ctx, PM_CMD_CALIB_DUMP, dump, sizeof(dump));
}

static rm_err_t pm_cmd_calib_apply(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                   size_t len)
{
    uint8_t ack = 0u;
    unsigned ch;
    rm_err_t rc = RM_OK;
    uint32_t token;

    if (len < 0x20u) {
        return RM_ERR_LEN;
    }
    token = rm_get_le32(&payload[0x1Cu]);
    if (ctx->state.calib_token_valid && (token != ctx->state.calib_token)) {
        (void)pm_cmd_send(ctx, PM_CMD_CALIB_APPLY, &ack, 1u);
        return RM_ERR_CRC;
    }
    if ((ctx->params == NULL) || (ctx->power == NULL)) {
        return RM_ERR_STATE;
    }
    for (ch = 0u; ch < PM_POWER_CHANNELS; ++ch) {
        float scale = rm_get_le_f32(&payload[ch * 4u]);
        float bias = rm_get_le_f32(&payload[12u + (ch * 4u)]);
        pm_power_calib_t cal;

        if ((!pm_cmd_float_ok(scale)) || (!pm_cmd_float_ok(bias))) {
            rc = RM_ERR_PARAM;
            break;
        }
        cal = ctx->power->cal[ch];
        cal.current_scale = scale;
        cal.current_bias = bias;
        (void)pm_power_sample_set_calib(ctx->power, ch, &cal);
        if (pm_params_save_channel(ctx->params, ch, &cal) != RM_OK) {
            rc = RM_ERR_IO;
            break;
        }
    }
    if (rc == RM_OK) {
        if (pm_params_set_factory_fg(ctx->params, rm_get_le32(&payload[24u])) !=
            RM_OK) {
            rc = RM_ERR_IO;
        }
    }
    if (rc == RM_OK) {
        ack = 1u;
    }
    (void)pm_cmd_send(ctx, PM_CMD_CALIB_APPLY, &ack, 1u);
    return rc;
}

static rm_err_t pm_cmd_loopback_test(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                     size_t len)
{
    uint8_t status = 0u;
    rm_err_t rc;

    (void)payload;
    if (len != 0u) {
        return RM_ERR_LEN;
    }
    if (ctx->autotest == NULL) {
        return RM_ERR_STATE;
    }
    rc = pm_autotest_loopback(ctx->autotest, PM_UART_A5, 20u);
    if (rc == RM_OK) {
        status = 1u;
    }
    (void)pm_cmd_send(ctx, PM_CMD_LOOPBACK_TEST, &status, 1u);
    return (rc == RM_OK) ? RM_OK : RM_ERR_IO;
}

static rm_err_t pm_cmd_debug_transport(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                       size_t len)
{
    pm_cmd_debug_record_t *record;
    uint8_t slot;

    if (len > PM_CMD_DEBUG_BUF_LEN) {
        return RM_ERR_LEN;
    }
    if (ctx->state.debug_queued >= PM_CMD_DEBUG_QUEUE_DEPTH) {
        ++ctx->state.debug_dropped;
        return RM_ERR_BUSY;
    }
    /* Keep the most recent record visible for diagnostics while the FIFO
     * preserves every record for the consumer. */
    if (len != 0u) {
        (void)memcpy(ctx->state.debug_buf, payload, len);
    }
    ctx->state.debug_len = len;
    ctx->state.debug_count++;

    slot = (uint8_t)((ctx->state.debug_head + ctx->state.debug_queued) %
                     PM_CMD_DEBUG_QUEUE_DEPTH);
    record = &ctx->state.debug_q[slot];
    record->cmd = ctx->state.debug_cmd;
    record->len = (uint16_t)len;
    if (len != 0u) {
        (void)memcpy(record->data, payload, len);
    }
    ++ctx->state.debug_queued;
    return RM_OK;
}

void pm_commands_set_debug_consumer(pm_cmd_ctx_t *ctx,
                                    pm_cmd_debug_consumer_fn consumer,
                                    void *user)
{
    if (ctx == NULL) {
        return;
    }
    ctx->debug_consumer = consumer;
    ctx->debug_user = user;
}

size_t pm_commands_debug_drain(pm_cmd_ctx_t *ctx)
{
    size_t delivered = 0u;

    if ((ctx == NULL) || (ctx->debug_consumer == NULL)) {
        return 0u;
    }
    while (ctx->state.debug_queued != 0u) {
        const pm_cmd_debug_record_t *record =
            &ctx->state.debug_q[ctx->state.debug_head];

        /* Do not pop a record the consumer could not take; a busy/failed
         * UART must leave it at the head for the next poll. */
        if (ctx->debug_consumer(ctx->debug_user, record->cmd, record->data,
                                record->len) != RM_OK) {
            break;
        }
        ctx->state.debug_head =
            (uint8_t)((ctx->state.debug_head + 1u) %
                      PM_CMD_DEBUG_QUEUE_DEPTH);
        --ctx->state.debug_queued;
        ++delivered;
    }
    return delivered;
}

static rm_err_t pm_cmd_debug_handler(pm_cmd_ctx_t *ctx, const uint8_t *payload,
                                     size_t len)
{
    return pm_cmd_debug_transport(ctx, payload, len);
}

const pm_cmd_entry_t *pm_commands_table(size_t *count)
{
    static const pm_cmd_entry_t k_table[] = {
        {PM_CMD_SET_ADDRESS, 2u, 2u, pm_cmd_set_address, 0u},
        {PM_CMD_REPORT_2F, 0u, 0u, pm_cmd_report_handler, 0u},
        {PM_CMD_FACTORY_FG, 21u, 0x200u, pm_cmd_factory_fg_handler, 0u},
        {PM_CMD_CHEAKIN_READ, 0u, 0u, pm_cmd_cheakin_read_handler, 0u},
        {PM_CMD_DEVICE_INFO, 0u, 0u, pm_cmd_device_info_handler, 0u},
        {PM_CMD_RESET, 0u, 0u, pm_cmd_reset_handler, 0u},
        {PM_CMD_LOOPBACK, 0u, 0x200u, pm_cmd_loopback_handler, 0u},
        {PM_CMD_FORWARD_103, 1u, 0x200u, pm_cmd_forward_103, 1u},
        {PM_CMD_FORWARD_301, 1u, 0x200u, pm_cmd_forward_301, 1u},
        {PM_CMD_FORWARD_305, 10u, 14u, pm_cmd_forward_305, 1u},
        {PM_CMD_PARAM_1200, 13u, 13u, pm_cmd_param_1200, 0u},
        {PM_CMD_PARAM_1204, 4u, 4u, pm_cmd_param_1204, 0u},
        {PM_CMD_ADDR_1500, 0u, 1u, pm_cmd_addr_1500, 0u},
        {PM_CMD_MOTOR_FORWARD, 20u, 20u, pm_cmd_motor_forward, 0u},
        {PM_CMD_CAN_FORWARD, 2u, 0x78u, pm_cmd_can_forward, 0u},
        {PM_CMD_POWER_CTRL, 3u, 3u, pm_cmd_power_ctrl, 0u},
        {PM_CMD_THRESHOLD, 0x18u, 0x18u, pm_cmd_thresholds, 0u},
        {PM_CMD_BUDGET_RELOAD, 1u, 1u, pm_cmd_budget_reload, 0u},
        {PM_CMD_THRESHOLD_ONE, 5u, 5u, pm_cmd_threshold_one, 0u},
        {PM_CMD_CAN_RAW, 14u, 14u, pm_cmd_can_raw, 0u},
        {PM_CMD_CALIB_DUMP, 0u, 0u, pm_cmd_calib_dump, 0u},
        {PM_CMD_CALIB_APPLY, 0x20u, 0x200u, pm_cmd_calib_apply, 0u},
        {PM_CMD_LOOPBACK_TEST, 0u, 0u, pm_cmd_loopback_test, 0u},
        {PM_CMD_DEBUG_1, 0u, 0x200u, pm_cmd_debug_handler, 0u},
        {PM_CMD_DEBUG_2, 0u, 0x200u, pm_cmd_debug_handler, 0u},
        {PM_CMD_DEBUG_3, 0u, 0x200u, pm_cmd_debug_handler, 0u},
        {PM_CMD_DEBUG_4, 0u, 0x200u, pm_cmd_debug_handler, 0u},
        {PM_CMD_DEBUG_5, 0u, 0x200u, pm_cmd_debug_handler, 0u},
        {PM_CMD_DEBUG_6, 0u, 0x200u, pm_cmd_debug_handler, 0u},
        {PM_CMD_DEBUG_7, 0u, 0x200u, pm_cmd_debug_handler, 0u},
        {PM_CMD_DEBUG_8, 0u, 0x200u, pm_cmd_debug_handler, 0u}
    };

    if (count != NULL) {
        *count = RM_ARRAY_SIZE(k_table);
    }
    return k_table;
}

static const pm_cmd_entry_t *pm_cmd_lookup(uint16_t cmd)
{
    size_t count = 0u;
    const pm_cmd_entry_t *table = pm_commands_table(&count);
    size_t i;

    for (i = 0u; i < count; ++i) {
        if (table[i].cmd == cmd) {
            return &table[i];
        }
    }
    return NULL;
}

void pm_commands_init(pm_cmd_ctx_t *ctx, const pm_hal_t *hal,
                      pm_power_sample_t *power, pm_protection_t *prot,
                      pm_output_t *out, pm_can_motor_t *can, pm_params_t *params,
                      struct pm_shell *shell, struct pm_autotest *autotest)
{
    if (ctx == NULL) {
        return;
    }
    (void)memset(ctx, 0, sizeof(*ctx));
    ctx->hal = hal;
    ctx->power = power;
    ctx->prot = prot;
    ctx->out = out;
    ctx->can = can;
    ctx->params = params;
    ctx->shell = shell;
    ctx->autotest = autotest;
    ctx->state.receiver = PM_MC_ADDR;
    ctx->state.robot_type = 0xFFu;
    ctx->state.robot_id = 0xFFu;
}

rm_err_t pm_commands_dispatch_frame(pm_cmd_ctx_t *ctx, rm_addr_t sender,
                                    uint16_t cmd,
                                    const uint8_t *payload, size_t len)
{
    const pm_cmd_entry_t *entry;

    if (ctx == NULL) {
        return RM_ERR_PARAM;
    }
    if ((payload == NULL) && (len != 0u)) {
        return RM_ERR_PARAM;
    }
    ctx->state.receiver = sender;
    entry = pm_cmd_lookup(cmd);
    if ((entry == NULL) || (entry->a5_only != 0u)) {
        return RM_ERR_NOT_FOUND;
    }
    if ((len < (size_t)entry->min_len) || (len > (size_t)entry->max_len)) {
        return RM_ERR_LEN;
    }
    if (cmd >= PM_CMD_DEBUG_FIRST && cmd <= PM_CMD_DEBUG_LAST && (cmd & 1u) != 0u) {
        ctx->state.debug_cmd = cmd;
    }
    {
        rm_err_t rc = entry->handler(ctx, payload, len);
        if ((rc == RM_OK) && pm_cmd_feeds_watchdog(cmd, sender.type) &&
            (ctx->rx_notify != NULL)) {
            ctx->rx_notify(ctx->rx_user);
        }
        return rc;
    }
}

rm_err_t pm_commands_dispatch(pm_cmd_ctx_t *ctx, uint16_t cmd,
                              const uint8_t *payload, size_t len)
{
    return pm_commands_dispatch_frame(ctx, PM_MC_ADDR, cmd, payload, len);
}

uint8_t pm_commands_error_code(rm_err_t err)
{
    switch (err) {
    case RM_OK:
        return 0u;
    case RM_ERR_NOT_FOUND:
        return 1u;
    case RM_ERR_PARAM:
    case RM_ERR_CRC:
        return 2u;
    case RM_ERR_STATE:
        return 3u;
    case RM_ERR_LEN:
    case RM_ERR_OVERFLOW:
        return 4u;
    case RM_ERR_IO:
    case RM_ERR_NOMEM:
        return 6u;
    case RM_ERR_UNSUPPORTED:
        return 7u;
    case RM_ERR_BUSY:
        return 9u;
    default:
        return 2u;
    }
}

void pm_commands_request_status(pm_cmd_ctx_t *ctx)
{
    if (ctx != NULL) {
        ctx->state.status_pending = 1u;
        ctx->state.status_seq++;
    }
}

rm_err_t pm_commands_send_1803(pm_cmd_ctx_t *ctx)
{
    uint8_t status[PM_POWER_CHANNELS];
    uint32_t seq;
    unsigned ch;

    if ((ctx == NULL) || (ctx->out == NULL)) {
        return RM_ERR_STATE;
    }
    seq = ctx->state.status_seq;
    for (ch = 0u; ch < PM_POWER_CHANNELS; ++ch) {
        uint8_t level = 0u;
        rm_err_t rc = pm_output_read_state(ctx->out, ch, &level);

        if (rc != RM_OK) {
            /* Do not publish a guessed "off" state; keep the report pending. */
            return rc;
        }
        status[ch] = (level != 0u) ? 2u : 1u;
    }
    {
        rm_err_t rc = pm_hal_frame_send(ctx->hal, PM_MC_ADDR, PM_CMD_POWER_STATUS,
                                        status, sizeof(status));

        if ((rc == RM_OK) && pm_hal_irq_available(ctx->hal)) {
            uint32_t irq = pm_hal_irq_save(ctx->hal);

            if (seq == ctx->state.status_seq) {
                ctx->state.status_pending = 0u;
            }
            pm_hal_irq_restore(ctx->hal, irq);
        } else if (rc == RM_OK) {
            ctx->state.status_pending = 0u;
        }
        return rc;
    }
}

rm_err_t pm_commands_send_1805(pm_cmd_ctx_t *ctx)
{
    uint8_t payload[12u * 4u];
    unsigned ch;

    if ((ctx == NULL) || (ctx->prot == NULL)) {
        return RM_ERR_STATE;
    }
    for (ch = 0u; ch < PM_POWER_CHANNELS; ++ch) {
        const pm_protection_ch_t *c = &ctx->prot->ch[ch];
        rm_put_le_f32(&payload[(ch * 16u) + 0u], c->voltage);
        rm_put_le_f32(&payload[(ch * 16u) + 4u], c->current);
        rm_put_le_f32(&payload[(ch * 16u) + 8u], c->average_power);
        rm_put_le_f32(&payload[(ch * 16u) + 12u], c->budget);
    }
    return pm_hal_frame_send(ctx->hal, PM_MC_ADDR, PM_CMD_POWER_VALUES, payload,
                             sizeof(payload));
}

rm_err_t pm_commands_send_1807(pm_cmd_ctx_t *ctx, const uint8_t *data, size_t len)
{
    uint8_t payload[PM_CMD_EXT_CAN_LEN];

    if ((ctx == NULL) || (data == NULL) || (len > PM_CMD_EXT_CAN_LEN)) {
        return RM_ERR_PARAM;
    }
    (void)memset(payload, 0, sizeof(payload));
    (void)memcpy(payload, data, len);
    (void)memcpy(ctx->state.extcan, payload, sizeof(payload));
    return pm_hal_frame_send(ctx->hal, PM_MC_ADDR, PM_CMD_EXT_CAN_FORWARD, payload,
                             sizeof(payload));
}

rm_err_t pm_commands_send_1800(pm_cmd_ctx_t *ctx, const uint8_t *payload, size_t len)
{
    if (ctx == NULL) {
        return RM_ERR_PARAM;
    }
    return pm_hal_frame_send(ctx->hal, PM_MC_ADDR, PM_CMD_STUDENT_UPLINK, payload, len);
}

rm_err_t pm_commands_a5_dispatch(pm_cmd_ctx_t *ctx, const pm_a5_frame_t *frame)
{
    if ((ctx == NULL) || (frame == NULL)) {
        return RM_ERR_PARAM;
    }
    switch (frame->id) {
    case PM_A5_ID_CAN_FEEDBACK:
        if (frame->len < PM_CAN_FEEDBACK_LEN) {
            return RM_ERR_LEN;
        }
        if (ctx->can != NULL) {
            pm_can_motor_set_feedback(ctx->can, frame->payload);
        }
        return RM_OK;
    case PM_CMD_LOOPBACK:
        return pm_hal_frame_send(ctx->hal, PM_MC_ADDR, PM_CMD_LOOPBACK, frame->payload,
                                 frame->len);
    case PM_CMD_FORWARD_103:
    case PM_CMD_FORWARD_301:
    case PM_CMD_FORWARD_305:
        return pm_cmd_forward_a5(ctx, frame->id, frame->payload, frame->len);
    default:
        break;
    }
    return RM_ERR_NOT_FOUND;
}
