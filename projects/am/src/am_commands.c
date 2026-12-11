#include "am/am_commands.h"

#include <string.h>

#include "rm/core/endian.h"

static rm_err_t am_cmd_respond(am_commands_ctx_t *ctx, uint16_t cmd,
                               const uint8_t *data, size_t len)
{
    if (ctx->send_response == NULL) {
        return RM_OK;
    }
    return ctx->send_response(ctx->user, cmd, data, len);
}

static void am_cmd_request_reset(am_commands_ctx_t *ctx)
{
    if (ctx->system_reset != NULL) {
        ctx->system_reset(ctx->user);
    }
}

/* Persist parameters.  A build without a flash backend keeps the record in
 * RAM; only real I/O failures are reported. */
static rm_err_t am_cmd_save(am_commands_ctx_t *ctx)
{
    rm_err_t err;

    if (ctx->params == NULL) {
        return RM_ERR_STATE;
    }
    err = am_params_save(ctx->params);
    return (err == RM_ERR_UNSUPPORTED) ? RM_OK : err;
}

static void am_cmd_uid_copy(const am_commands_ctx_t *ctx, uint8_t *out)
{
    if (ctx->uid != NULL) {
        memcpy(out, ctx->uid, AM_PARAMS_UID_SIZE);
    } else {
        memset(out, 0, AM_PARAMS_UID_SIZE);
    }
}

static float am_cmd_channel_baseline(const am_commands_ctx_t *ctx, uint8_t ch)
{
    const am_attack_channel_t *state;

    if (ctx->attack == NULL) {
        return 0.0f;
    }
    state = am_attack_channel_state(ctx->attack, ch);
    return (state != NULL) ? (float)state->baseline : 0.0f;
}

/* ------------------------------------------------------------------ 0x04 */
static rm_err_t am_cmd_set_robot_identity(am_commands_ctx_t *ctx,
                                           uint8_t type, uint8_t id)
{
    uint8_t old_type;
    uint8_t old_id;
    rm_err_t err;

    if (ctx->params == NULL) {
        return RM_ERR_STATE;
    }
    old_type = ctx->params->record.robot_type;
    old_id = ctx->params->record.robot_id;
    if ((old_type == type) && (old_id == id)) {
        return RM_OK;
    }
    ctx->params->record.robot_type = type;
    ctx->params->record.robot_id = id;
    err = am_cmd_save(ctx);
    if (err != RM_OK) {
        ctx->params->record.robot_type = old_type;
        ctx->params->record.robot_id = old_id;
        return err;
    }
    am_cmd_request_reset(ctx);
    return RM_OK;
}

static rm_err_t am_cmd_04_set_id(am_commands_ctx_t *ctx,
                                 const am_cmd_frame_t *frame)
{
    return am_cmd_set_robot_identity(ctx, frame->payload[0], frame->payload[1]);
}

/* --------------------------------------------------------------- 0x05/06 */
static rm_err_t am_cmd_05_set_config(am_commands_ctx_t *ctx,
                                     const am_cmd_frame_t *frame)
{
    uint32_t word = rm_get_le32(frame->payload);

    if (ctx->params == NULL) {
        return RM_ERR_STATE;
    }
    if (am_params_config_word(ctx->params) == word) {
        return RM_OK;
    }
    {
        uint32_t old = am_params_config_word(ctx->params);
        rm_err_t err;

        am_params_set_config_word(ctx->params, word);
        err = am_cmd_save(ctx);
        if (err != RM_OK) {
            am_params_set_config_word(ctx->params, old);
            return err;
        }
    }
    return RM_OK;
}

static rm_err_t am_cmd_06_set_config_live(am_commands_ctx_t *ctx,
                                          const am_cmd_frame_t *frame)
{
    if (ctx->params == NULL) {
        return RM_ERR_STATE;
    }
    am_params_set_config_word(ctx->params, rm_get_le32(frame->payload));
    return RM_OK;
}

/* ------------------------------------------------------------------ 0x2B */
static rm_err_t am_cmd_2b_led(am_commands_ctx_t *ctx,
                              const am_cmd_frame_t *frame)
{
    if (ctx->led == NULL) {
        return RM_ERR_UNSUPPORTED;
    }
    return am_led_on_command(ctx->led, AM_LED_CMD_CHANNEL, frame->payload,
                             frame->len);
}

/* ------------------------------------------------------------------ 0x2E */
static rm_err_t am_cmd_2e_group(am_commands_ctx_t *ctx,
                                const am_cmd_frame_t *frame)
{
    if (ctx->led == NULL) {
        return RM_ERR_UNSUPPORTED;
    }
    return am_led_on_command(ctx->led, AM_LED_CMD_GROUP, frame->payload,
                             frame->len);
}

/* ------------------------------------------------------------------ 0x2F */
/* Small fixed-point formatter for 0x2F.  newlib's float printf would add
 * about 25 KiB of code and push the AM stack image into overflow. */
static size_t am_cmd_put_char(char *buf, size_t cap, size_t pos, char c)
{
    if ((pos + 1u) < cap) {
        buf[pos] = c;
        return pos + 1u;
    }
    /* Saturate: the returned length must never exceed the buffer, or the
     * 0x2C/0x2F sender would copy bytes past it. */
    return pos;
}

static size_t am_cmd_put_str(char *buf, size_t cap, size_t pos,
                             const char *text)
{
    while (*text != '\0') {
        pos = am_cmd_put_char(buf, cap, pos, *text);
        ++text;
    }
    return pos;
}

static size_t am_cmd_put_u32(char *buf, size_t cap, size_t pos, uint32_t v)
{
    char digits[10];
    size_t n = 0u;

    do {
        digits[n] = (char)('0' + (int)(v % 10u));
        ++n;
        v /= 10u;
    } while ((v != 0u) && (n < sizeof(digits)));
    while (n != 0u) {
        --n;
        pos = am_cmd_put_char(buf, cap, pos, digits[n]);
    }
    return pos;
}

static size_t am_cmd_put_int(char *buf, size_t cap, size_t pos, int32_t v)
{
    if (v < 0) {
        pos = am_cmd_put_char(buf, cap, pos, '-');
        return am_cmd_put_u32(buf, cap, pos,
                              (uint32_t)(-(v + 1)) + 1u);
    }
    return am_cmd_put_u32(buf, cap, pos, (uint32_t)v);
}

static size_t am_cmd_put_float(char *buf, size_t cap, size_t pos, float v)
{
    uint32_t whole;
    uint32_t frac;
    char digits[6];
    size_t i;

    if (v != v) {
        return am_cmd_put_str(buf, cap, pos, "nan");
    }
    if ((v > 1.0e9f) || (v < -1.0e9f)) {
        if (v < 0.0f) {
            pos = am_cmd_put_char(buf, cap, pos, '-');
        }
        return am_cmd_put_str(buf, cap, pos, "inf");
    }
    if (v < 0.0f) {
        pos = am_cmd_put_char(buf, cap, pos, '-');
        v = -v;
    }
    whole = (uint32_t)v;
    frac = (uint32_t)((v - (float)whole) * 1000000.0f + 0.5f);
    if (frac >= 1000000u) {
        ++whole;
        frac -= 1000000u;
    }
    pos = am_cmd_put_u32(buf, cap, pos, whole);
    pos = am_cmd_put_char(buf, cap, pos, '.');
    for (i = 0u; i < 6u; ++i) {
        digits[5u - i] = (char)('0' + (int)(frac % 10u));
        frac /= 10u;
    }
    for (i = 0u; i < 6u; ++i) {
        pos = am_cmd_put_char(buf, cap, pos, digits[i]);
    }
    return pos;
}

/* Reference 080090F8 formats a 0x100-byte ASCII status into a zero-filled
 * buffer.  The three LED counters are taken from the LED descriptor's
 * per-channel +4 field; this model exposes the channel brightness there. */
static rm_err_t am_cmd_2f_stats(am_commands_ctx_t *ctx,
                                const am_cmd_frame_t *frame)
{
    char text[0x100];
    float bias[4];
    float life = -1.0f;
    size_t pos = 0u;
    int bullent = 0;
    int glof = 0;
    int collision = 0;
    bool broken = false;
    int source;
    uint8_t ch;

    RM_UNUSED(frame);
    if (ctx->params == NULL) {
        return RM_ERR_STATE;
    }
    memset(text, 0, sizeof(text));
    memset(bias, 0, sizeof(bias));

    for (ch = 0u; ch < 4u; ++ch) {
        if (am_params_armor_state(ctx->params, ch) != 0u) {
            broken = true;
        }
    }
    if (broken) {
        pos = am_cmd_put_str(text, sizeof(text), pos, "##!!BROKEN!!##");
    }

    /* Reference runtime byte +0x4C is set to 1 when the parameter image
     * validates; only then are the bias values and life defined. */
    source = (ctx->params->loaded && !ctx->params->defaults_applied) ? 1 : 0;
    if (source == 1) {
        float sum = 0.0f;

        for (ch = 0u; ch < 4u; ++ch) {
            float delta = (float)((ctx->adc_means != NULL)
                                      ? ctx->adc_means[ch]
                                      : 0u) -
                          am_params_channel_offset(ctx->params, ch);

            if (delta < 0.0f) {
                delta = -delta;
            }
            bias[ch] = delta * am_params_channel_scale(ctx->params, ch);
            sum += bias[ch];
        }
        life = 1.0f - (sum / 40.0f);
        if (life < 0.0f) {
            life = 0.0f;
        } else if (life > 1.0f) {
            life = 1.0f;
        }
    }
    if (ctx->led != NULL) {
        bullent = (int)ctx->led->brightness[0];
        glof = (int)ctx->led->brightness[1];
        collision = (int)ctx->led->brightness[2];
    }

    pos = am_cmd_put_str(text, sizeof(text), pos, "id:");
    pos = am_cmd_put_int(text, sizeof(text), pos,
                         (int32_t)ctx->params->record.group);
    pos = am_cmd_put_str(text, sizeof(text), pos, ",life:");
    pos = am_cmd_put_float(text, sizeof(text), pos, life);
    pos = am_cmd_put_str(text, sizeof(text), pos, ",bullent:");
    pos = am_cmd_put_int(text, sizeof(text), pos, bullent);
    pos = am_cmd_put_str(text, sizeof(text), pos, ",glof:");
    pos = am_cmd_put_int(text, sizeof(text), pos, glof);
    pos = am_cmd_put_str(text, sizeof(text), pos, ",collision:");
    pos = am_cmd_put_int(text, sizeof(text), pos, collision);
    pos = am_cmd_put_str(text, sizeof(text), pos, ",bias:(");
    pos = am_cmd_put_float(text, sizeof(text), pos, bias[0]);
    pos = am_cmd_put_char(text, sizeof(text), pos, ',');
    pos = am_cmd_put_float(text, sizeof(text), pos, bias[1]);
    pos = am_cmd_put_char(text, sizeof(text), pos, ',');
    pos = am_cmd_put_float(text, sizeof(text), pos, bias[2]);
    pos = am_cmd_put_char(text, sizeof(text), pos, ',');
    pos = am_cmd_put_float(text, sizeof(text), pos, bias[3]);
    pos = am_cmd_put_str(text, sizeof(text), pos, "),data source:");
    pos = am_cmd_put_int(text, sizeof(text), pos, source);
    (void)pos;
    return am_cmd_respond(ctx, AM_CMD_STATS, (const uint8_t *)text,
                          sizeof(text));
}

/* --------------------------------------------------------------- 0x31/32 */
static rm_err_t am_cmd_31_save_attack(am_commands_ctx_t *ctx,
                                      const am_cmd_frame_t *frame)
{
    uint8_t old[0x15];
    rm_err_t err;

    if (ctx->params == NULL) {
        return RM_ERR_STATE;
    }
    memcpy(old, ctx->params->record.attack_params, sizeof(old));
    memcpy(ctx->params->record.attack_params, frame->payload, sizeof(old));
    err = am_cmd_save(ctx);
    if (err != RM_OK) {
        memcpy(ctx->params->record.attack_params, old, sizeof(old));
    }
    return err;
}

static rm_err_t am_cmd_32_report_attack(am_commands_ctx_t *ctx,
                                        const am_cmd_frame_t *frame)
{
    uint8_t out[0x15];

    RM_UNUSED(frame);
    if ((ctx->params != NULL) &&
        (rm_get_le32(ctx->params->record.attack_params) ==
         AM_PARAMS_ATTACK_MAGIC)) {
        memcpy(out, ctx->params->record.attack_params, sizeof(out));
    } else {
        memset(out, 0, sizeof(out));
        rm_put_le32(out, AM_PARAMS_ATTACK_MAGIC);
        out[4] = 1u;
    }
    return am_cmd_respond(ctx, AM_CMD_ATTACK_PARAMS_REPLY, out, sizeof(out));
}

/* ------------------------------------------------------------------ 0x80 */
static rm_err_t am_cmd_80_device_info(am_commands_ctx_t *ctx,
                                      const am_cmd_frame_t *frame)
{
    uint8_t out[0xE4];

    /* Reference 0800D85C stays silent once armor slot 2 has been armed by
     * a 0x240+group frame. */
    if ((ctx->params != NULL) &&
        (am_params_armor_state(ctx->params, 2u) == 2u)) {
        return RM_OK;
    }
    if (frame->len == 0u) {
        memset(out, 0, 0x18u);
        am_cmd_uid_copy(ctx, out);
        out[12] = 6u;
        out[13] = 0u;
        out[14] = 0u;
        out[15] = 4u;
        return am_cmd_respond(ctx, AM_CMD_DEVICE_INFO, out, 0x18u);
    }
    if (frame->payload[0] != 1u) {
        return RM_ERR_PARAM;
    }
    if (ctx->params == NULL) {
        return RM_ERR_STATE;
    }
    memcpy(out, &ctx->params->record, AM_PARAMS_USER_SIZE);
    out[0xE0] = 6u;
    out[0xE1] = 0u;
    out[0xE2] = 0u;
    out[0xE3] = 4u;
    return am_cmd_respond(ctx, AM_CMD_DEVICE_INFO, out, sizeof(out));
}

/* --------------------------------------------------------------- 0x81/85 */
static rm_err_t am_cmd_81_85_status(am_commands_ctx_t *ctx,
                                    const am_cmd_frame_t *frame)
{
    uint8_t out[13];

    RM_UNUSED(frame);
    out[0] = 7u;
    am_cmd_uid_copy(ctx, &out[1]);
    return am_cmd_respond(ctx, AM_CMD_STATUS_81, out, sizeof(out));
}

/* ----------------------------------------------------------------- 0x100 */
static rm_err_t am_cmd_100_forward(am_commands_ctx_t *ctx,
                                   const am_cmd_frame_t *frame)
{
    return am_cmd_respond(ctx, AM_CMD_FORWARD, frame->payload, frame->len);
}

/* --------------------------------------------------------------- 0x1005 */
static rm_err_t am_cmd_1005_set_group(am_commands_ctx_t *ctx,
                                      const am_cmd_frame_t *frame)
{
    uint8_t group = frame->payload[0];

    if (ctx->params == NULL) {
        return RM_ERR_STATE;
    }
    if (ctx->addressing_active) {
        /* While the 0xFF auto-addressing completion/notification is in
         * flight, no 0x1005 (including another 0xFF) may change the group
         * or bypass the reference 100-tick wait. */
        return RM_OK;
    }
    if (group == 0xFFu) {
        /* Reference 0800A140: enter the calibration/addressing loop. */
        ctx->params->record.group = 0xFFu;
        ctx->addressing_active = true;
        ctx->addressing_steps = 0u;
        ctx->raw250_pending = false;
        return RM_OK;
    }
    if (ctx->params->record.group == group) {
        return RM_OK;
    }
    {
        uint8_t old = ctx->params->record.group;
        rm_err_t err;

        ctx->params->record.group = group;
        err = am_params_save(ctx->params);
        if (err != RM_OK) {
            ctx->params->record.group = old;
            return err;
        }
    }
    am_cmd_request_reset(ctx);
    return RM_OK;
}

/* --------------------------------------------------------------- 0x1007 */
static rm_err_t am_cmd_1007_peak(am_commands_ctx_t *ctx,
                                 const am_cmd_frame_t *frame)
{
    uint8_t out[0x4C];
    const am_attack_channel_t *state = NULL;
    uint8_t peak_bin = 0u;

    memset(out, 0, sizeof(out));
    if (ctx->attack != NULL) {
        uint8_t ch;
        uint8_t best = 0u;
        float best_score = -1.0f;
        for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
            state = am_attack_channel_state(ctx->attack, ch);
            if ((state != NULL) && (state->score > best_score)) {
                best_score = state->score;
                best = ch;
            }
        }
        state = am_attack_channel_state(ctx->attack, best);
        if (state != NULL) {
            peak_bin = state->peak_bin;
            rm_put_le16(&out[0], (uint16_t)peak_bin);
            rm_put_le_f32(&out[2], state->bins[peak_bin]);
            rm_put_le_f32(&out[6], state->score);
        }
    }
    memcpy(&out[10], frame->payload, 0x20u);
    return am_cmd_respond(ctx, AM_CMD_PEAK, out, sizeof(out));
}

/* --------------------------------------------------------------- 0x1009 */
static rm_err_t am_cmd_1009_scaled(am_commands_ctx_t *ctx,
                                   const am_cmd_frame_t *frame)
{
    uint8_t out[17];
    uint8_t ch;

    RM_UNUSED(frame);
    out[0] = (ctx->params != NULL) ? ctx->params->record.group : 0u;
    for (ch = 0u; ch < 4u; ++ch) {
        float scale = (ctx->params != NULL)
                          ? am_params_channel_scale(ctx->params, ch)
                          : 1.0f;
        float offset = (ctx->params != NULL)
                           ? am_params_channel_offset(ctx->params, ch)
                           : 0.0f;
        float value = (am_cmd_channel_baseline(ctx, ch) - offset) * scale /
                      10.0f;
        rm_put_le_f32(&out[1u + (4u * (size_t)ch)], value);
    }
    return am_cmd_respond(ctx, AM_CMD_SCALED, out, sizeof(out));
}

/* --------------------------------------------------------------- 0x100A */
static rm_err_t am_cmd_100a_restart(am_commands_ctx_t *ctx,
                                    const am_cmd_frame_t *frame)
{
    RM_UNUSED(frame);
    if (ctx->attack != NULL) {
        am_attack_reset(ctx->attack);
    }
    return RM_OK;
}

/* --------------------------------------------------------------- 0x100E */
static rm_err_t am_cmd_100e_reinit(am_commands_ctx_t *ctx,
                                   const am_cmd_frame_t *frame)
{
    ctx->reinit_request = frame->payload[0];
    return RM_OK;
}

/* --------------------------------------------------------------- 0x1010 */
static rm_err_t am_cmd_1010_uid(am_commands_ctx_t *ctx,
                                const am_cmd_frame_t *frame)
{
    uint8_t out[AM_PARAMS_UID_SIZE];

    RM_UNUSED(frame);
    am_cmd_uid_copy(ctx, out);
    return am_cmd_respond(ctx, AM_CMD_UID, out, sizeof(out));
}

/* --------------------------------------------------------------- 0x1011 */
static rm_err_t am_cmd_1011_match_uid(am_commands_ctx_t *ctx,
                                      const am_cmd_frame_t *frame)
{
    uint8_t group = frame->payload[0];

    if (ctx->params == NULL) {
        return RM_ERR_STATE;
    }
    if ((ctx->uid == NULL) ||
        (memcmp(&frame->payload[1], ctx->uid, AM_PARAMS_UID_SIZE) != 0)) {
        return RM_ERR_NOT_FOUND;
    }
    if (ctx->params->record.group != group) {
        uint8_t old = ctx->params->record.group;
        rm_err_t err;

        ctx->params->record.group = group;
        err = am_params_save(ctx->params);
        if (err != RM_OK) {
            ctx->params->record.group = old;
            return err;
        }
        am_cmd_request_reset(ctx);
    }
    return RM_OK;
}

/* --------------------------------------------------------------- 0x1012 */
static rm_err_t am_cmd_1012_adc(am_commands_ctx_t *ctx,
                                const am_cmd_frame_t *frame)
{
    uint8_t out[32];
    uint8_t ch;

    RM_UNUSED(frame);
    for (ch = 0u; ch < 4u; ++ch) {
        float scale = (ctx->params != NULL)
                          ? am_params_channel_scale(ctx->params, ch)
                          : 1.0f;
        float offset = (ctx->params != NULL)
                           ? am_params_channel_offset(ctx->params, ch)
                           : 0.0f;
        rm_put_le_f32(&out[4u * (size_t)ch], scale);
        rm_put_le16(&out[16u + (2u * (size_t)ch)],
                    (uint16_t)(int16_t)offset);
        rm_put_le16(&out[24u + (2u * (size_t)ch)],
                    (uint16_t)am_cmd_channel_baseline(ctx, ch));
    }
    return am_cmd_respond(ctx, AM_CMD_ADC, out, sizeof(out));
}

/* --------------------------------------------------------------- 0x1013 */
static rm_err_t am_cmd_1013_raw(am_commands_ctx_t *ctx,
                                const am_cmd_frame_t *frame)
{
    uint8_t out[16];
    uint8_t ch;

    RM_UNUSED(frame);
    for (ch = 0u; ch < 4u; ++ch) {
        float scale = (ctx->params != NULL)
                          ? am_params_channel_scale(ctx->params, ch)
                          : 1.0f;
        float offset = (ctx->params != NULL)
                           ? am_params_channel_offset(ctx->params, ch)
                           : 0.0f;
        float value = (am_cmd_channel_baseline(ctx, ch) - offset) * scale;
        rm_put_le_f32(&out[4u * (size_t)ch], value);
    }
    return am_cmd_respond(ctx, AM_CMD_RAW, out, sizeof(out));
}

/* --------------------------------------------------------------- 0x1015 */
static rm_err_t am_cmd_1015_send(am_commands_ctx_t *ctx,
                                 const am_cmd_frame_t *frame)
{
    if ((frame == NULL) || (frame->len == 0u) || (frame->payload == NULL)) {
        return RM_ERR_LEN;
    }
    ctx->report_receiver = frame->payload[0];
    ctx->report_configured = true;
    return RM_OK;
}

/* --------------------------------------------------------------- 0x1016 */
static rm_err_t am_cmd_1016_clear(am_commands_ctx_t *ctx,
                                  const am_cmd_frame_t *frame)
{
    uint8_t old[4];
    rm_err_t err;
    uint8_t ch;

    RM_UNUSED(frame);
    if (ctx->params == NULL) {
        return RM_ERR_STATE;
    }
    memcpy(old, ctx->params->record.armor_state, sizeof(old));
    for (ch = 0u; ch < 4u; ++ch) {
        am_params_set_armor_state(ctx->params, ch, 0u);
    }
    err = am_cmd_save(ctx);
    if (err != RM_OK) {
        memcpy(ctx->params->record.armor_state, old, sizeof(old));
    }
    return err;
}

/* --------------------------------------------------------------- 0x1017 */
static bool am_cmd_float_in_range(float value)
{
    return (value >= 1.0f) && (value < 7.0f);
}

static rm_err_t am_cmd_1017_thresholds(am_commands_ctx_t *ctx,
                                       const am_cmd_frame_t *frame)
{
    float bias = rm_get_le_f32(&frame->payload[0]);
    float low = rm_get_le_f32(&frame->payload[4]);
    float high = rm_get_le_f32(&frame->payload[8]);
    uint8_t out[12];

    if (ctx->params == NULL) {
        return RM_ERR_STATE;
    }
    if (!am_cmd_float_in_range(bias)) {
        return RM_ERR_PARAM;
    }
    ctx->threshold_received = true;
    if (memcmp(ctx->params->record.beat_bias, frame->payload, 12u) != 0) {
        uint8_t old[12];
        rm_err_t err;

        /* Reference 0800DC08 logs the pre-save mismatch through 0x2C,
         * including the old/new float pairs. */
        if (ctx->telemetry != NULL) {
            char log[80];
            size_t at = 0u;

            at = am_cmd_put_str(log, sizeof(log), at, "err 00 b:");
            at = am_cmd_put_float(
                log, sizeof(log), at,
                rm_get_le_f32(&ctx->params->record.beat_bias[0]));
            at = am_cmd_put_char(log, sizeof(log), at, ':');
            at = am_cmd_put_float(log, sizeof(log), at, bias);
            at = am_cmd_put_str(log, sizeof(log), at, ",l:");
            at = am_cmd_put_float(
                log, sizeof(log), at,
                rm_get_le_f32(&ctx->params->record.threshold_low[0]));
            at = am_cmd_put_char(log, sizeof(log), at, ':');
            at = am_cmd_put_float(log, sizeof(log), at, low);
            at = am_cmd_put_str(log, sizeof(log), at, ",h:");
            at = am_cmd_put_float(
                log, sizeof(log), at,
                rm_get_le_f32(&ctx->params->record.threshold[0]));
            at = am_cmd_put_char(log, sizeof(log), at, ':');
            at = am_cmd_put_float(log, sizeof(log), at, high);
            (void)am_telemetry_send_error_text(
                ctx->telemetry, (const uint8_t *)log, at);
        }
        memcpy(old, ctx->params->record.beat_bias, sizeof(old));
        am_params_set_beat_bias(ctx->params, bias);
        am_params_set_threshold_low(ctx->params, low);
        am_params_set_threshold(ctx->params, high);
        err = am_cmd_save(ctx);
        if (err != RM_OK) {
            memcpy(ctx->params->record.beat_bias, old, sizeof(old));
            return err;
        }
    }
    rm_put_le_f32(&out[0], am_params_beat_bias(ctx->params));
    rm_put_le_f32(&out[4], am_params_threshold_low(ctx->params));
    rm_put_le_f32(&out[8], am_params_threshold(ctx->params));
    return am_cmd_respond(ctx, AM_CMD_THRESHOLDS, out, sizeof(out));
}

/* --------------------------------------------------------------- 0x1018 */
static rm_err_t am_cmd_1018_report(am_commands_ctx_t *ctx,
                                   const am_cmd_frame_t *frame)
{
    uint8_t out[12];

    RM_UNUSED(frame);
    if (ctx->params == NULL) {
        return RM_ERR_STATE;
    }
    rm_put_le_f32(&out[0], am_params_beat_bias(ctx->params));
    rm_put_le_f32(&out[4], am_params_threshold_low(ctx->params));
    rm_put_le_f32(&out[8], am_params_threshold(ctx->params));
    return am_cmd_respond(ctx, AM_CMD_REPORT, out, sizeof(out));
}

/* --------------------------------------------------------------- 0x101A */
static rm_err_t am_cmd_101a_led_config(am_commands_ctx_t *ctx,
                                       const am_cmd_frame_t *frame)
{
    uint8_t old[0x30];
    rm_err_t err;

    if (ctx->params == NULL) {
        return RM_ERR_STATE;
    }
    memcpy(old, ctx->params->record.led_config, sizeof(old));
    memcpy(ctx->params->record.led_config, frame->payload, sizeof(old));
    err = am_cmd_save(ctx);
    if (err != RM_OK) {
        memcpy(ctx->params->record.led_config, old, sizeof(old));
    }
    return err;
}

/* --------------------------------------------------------------- 0x101B */
static rm_err_t am_cmd_101b_led_report(am_commands_ctx_t *ctx,
                                       const am_cmd_frame_t *frame)
{
    rm_err_t err;

    RM_UNUSED(frame);
    if (ctx->params == NULL) {
        return RM_ERR_STATE;
    }
    /* Reference 0800B778 copies the 0xE0-byte user page back into the RAM
     * config record before replying with config+0x57. */
    err = am_params_load(ctx->params);
    if (err != RM_OK) {
        return err;
    }
    return am_cmd_respond(ctx, AM_CMD_LED_REPORT, ctx->params->record.led_config,
                          0x30u);
}

/* --------------------------------------------------------------- 0x1100 */
static rm_err_t am_cmd_1100_forward(am_commands_ctx_t *ctx,
                                    const am_cmd_frame_t *frame)
{
    uint16_t len;

    if (ctx->telemetry == NULL) {
        return RM_ERR_STATE;
    }
    /* Reference 0800A6C0: data = payload, length = u16 at +4, delay = u16
     * at +6.  Delay 0 sends immediately; 1..99 clamps to 100 ms. */
    len = rm_get_le16(&frame->payload[4]);
    return am_telemetry_send_error(ctx->telemetry, frame->payload, len,
                                   rm_get_le16(&frame->payload[6]));
}

/* --------------------------------------------------------------- 0x1103 */
static rm_err_t am_cmd_1103_mailbox(am_commands_ctx_t *ctx,
                                    const am_cmd_frame_t *frame)
{
    uint32_t value = rm_get_le32(frame->payload);

    ctx->mailbox = value;
    if (ctx->mailbox_post != NULL) {
        ctx->mailbox_post(ctx->user, value);
    }
    return RM_OK;
}

/* --------------------------------------------------------------- 0x1500 */
static rm_err_t am_cmd_1500_set_addr(am_commands_ctx_t *ctx,
                                     const am_cmd_frame_t *frame)
{
    if (frame->sender_type != 1u) {
        return RM_OK;
    }
    return am_cmd_set_robot_identity(ctx, frame->robot_type, frame->robot_id);
}

/* --------------------------------------------------------------- 0x1506 */
static rm_err_t am_cmd_1506_reinit(am_commands_ctx_t *ctx,
                                   const am_cmd_frame_t *frame)
{
    RM_UNUSED(frame);
    am_cmd_request_reset(ctx);
    return RM_OK;
}

/* ---------------------------------------------------------------- table */
const am_cmd_entry_t am_cmd_table[AM_CMD_COUNT] = {
    {AM_CMD_SET_ID, 2u, 2u, am_cmd_04_set_id},
    {AM_CMD_SET_CONFIG, 4u, 4u, am_cmd_05_set_config},
    {AM_CMD_SET_CONFIG_LIVE, 4u, 4u, am_cmd_06_set_config_live},
    {AM_CMD_LED, 4u, 4u, am_cmd_2b_led},
    {AM_CMD_GROUP, 1u, 1u, am_cmd_2e_group},
    {AM_CMD_STATS, 0u, 0u, am_cmd_2f_stats},
    {AM_CMD_SAVE_ATTACK, 0x15u, 0x15u, am_cmd_31_save_attack},
    {AM_CMD_REPORT_ATTACK, 0u, 0u, am_cmd_32_report_attack},
    {AM_CMD_DEVICE_INFO, 0u, 1u, am_cmd_80_device_info},
    {AM_CMD_STATUS_81, 0u, 0u, am_cmd_81_85_status},
    {AM_CMD_STATUS_85, 0u, 0u, am_cmd_81_85_status},
    {AM_CMD_FORWARD, 0u, 0x0200u, am_cmd_100_forward},
    {AM_CMD_SET_GROUP, 1u, 1u, am_cmd_1005_set_group},
    {AM_CMD_PEAK, 0x20u, 0x20u, am_cmd_1007_peak},
    {AM_CMD_SCALED, 0u, 0u, am_cmd_1009_scaled},
    {AM_CMD_RESTART, 0u, 0u, am_cmd_100a_restart},
    {AM_CMD_REINIT, 1u, 1u, am_cmd_100e_reinit},
    {AM_CMD_UID, 0u, 0u, am_cmd_1010_uid},
    {AM_CMD_MATCH_UID, 13u, 13u, am_cmd_1011_match_uid},
    {AM_CMD_ADC, 0u, 0u, am_cmd_1012_adc},
    {AM_CMD_RAW, 0u, 0u, am_cmd_1013_raw},
    {AM_CMD_SEND, 1u, 8u, am_cmd_1015_send},
    {AM_CMD_CLEAR, 0u, 0u, am_cmd_1016_clear},
    {AM_CMD_THRESHOLDS, 12u, 12u, am_cmd_1017_thresholds},
    {AM_CMD_REPORT, 0u, 1u, am_cmd_1018_report},
    {AM_CMD_LED_CONFIG, 0x30u, 0x30u, am_cmd_101a_led_config},
    {AM_CMD_LED_REPORT, 0u, 0u, am_cmd_101b_led_report},
    {AM_CMD_FORWARD_1100, 8u, 8u, am_cmd_1100_forward},
    {AM_CMD_MAILBOX, 4u, 4u, am_cmd_1103_mailbox},
    {AM_CMD_SET_ADDR, 0u, 8u, am_cmd_1500_set_addr},
    {AM_CMD_REINIT_1506, 0u, 0u, am_cmd_1506_reinit}
};

RM_STATIC_ASSERT((sizeof(am_cmd_table) / sizeof(am_cmd_table[0])) ==
                     AM_CMD_COUNT,
                 "AM command table must contain 31 entries");

static const am_cmd_entry_t *am_cmd_find(uint16_t cmd)
{
    size_t lo = 0u;
    size_t hi = AM_CMD_COUNT;

    while (lo < hi) {
        size_t mid = lo + ((hi - lo) / 2u);
        if (am_cmd_table[mid].cmd < cmd) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    if ((lo < AM_CMD_COUNT) && (am_cmd_table[lo].cmd == cmd)) {
        return &am_cmd_table[lo];
    }
    return NULL;
}

static uint8_t am_cmd_proto_error(rm_err_t err)
{
    switch (err) {
    case RM_OK:
        return AM_PROTO_ERR_NONE;
    case RM_ERR_LEN:
        return AM_PROTO_ERR_BAD_LEN;
    case RM_ERR_IO:
        return AM_PROTO_ERR_FRAME_LEN;
    case RM_ERR_NOMEM:
        return AM_PROTO_ERR_NOMEM;
    case RM_ERR_PARAM:
    case RM_ERR_NOT_FOUND:
    case RM_ERR_UNSUPPORTED:
    case RM_ERR_STATE:
    default:
        return AM_PROTO_ERR_PARAM;
    }
}

rm_err_t am_commands_dispatch(am_commands_ctx_t *ctx,
                              const am_cmd_frame_t *frame,
                              uint8_t *proto_err)
{
    const am_cmd_entry_t *entry;
    rm_err_t err;

    if (proto_err != NULL) {
        *proto_err = AM_PROTO_ERR_NONE;
    }
    if ((ctx == NULL) || (frame == NULL)) {
        if (proto_err != NULL) {
            *proto_err = AM_PROTO_ERR_PARAM;
        }
        return RM_ERR_PARAM;
    }
    if ((frame->len > 0u) && (frame->payload == NULL)) {
        if (proto_err != NULL) {
            *proto_err = AM_PROTO_ERR_BAD_LEN;
        }
        return RM_ERR_LEN;
    }

    entry = am_cmd_find(frame->cmd);
    if (entry == NULL) {
        if (proto_err != NULL) {
            *proto_err = AM_PROTO_ERR_NO_HANDLER;
        }
        return RM_ERR_NOT_FOUND;
    }
    if ((frame->len < entry->min_len) || (frame->len > entry->max_len)) {
        if (proto_err != NULL) {
            *proto_err = AM_PROTO_ERR_BAD_LEN;
        }
        return RM_ERR_LEN;
    }

    /* Replies go back to the sender of the accepted request. */
    ctx->reply_receiver_type = frame->sender_type;
    ctx->reply_receiver_id = frame->sender_id;
    ctx->request_kind = frame->kind;
    err = entry->handler(ctx, frame);
    if (err != RM_OK) {
        if (proto_err != NULL) {
            *proto_err = am_cmd_proto_error(err);
        }
    }
    return err;
}
