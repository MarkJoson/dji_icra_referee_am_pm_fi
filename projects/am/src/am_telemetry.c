#include "am/am_telemetry.h"

#include <string.h>

#include "rm/core/endian.h"
#include "rm/crypto/crc.h"

static rm_err_t am_telemetry_raw(am_telemetry_t *t, uint32_t id,
                                 const uint8_t *data, size_t len)
{
    if ((t->hal == NULL) || (t->hal->can_send == NULL)) {
        return RM_ERR_UNSUPPORTED;
    }
    if (len > 8u) {
        return RM_ERR_LEN;
    }
    return t->hal->can_send(t->hal->ctx, id, data, len);
}

static rm_err_t am_telemetry_tx(am_telemetry_t *t, uint16_t cmd,
                                const uint8_t *data, size_t len)
{
    if (t->tx == NULL) {
        return RM_ERR_UNSUPPORTED;
    }
    return t->tx(t->tx_user, cmd, data, len);
}

rm_err_t am_telemetry_init(am_telemetry_t *t, const am_hal_t *hal,
                           const am_params_t *params, am_telemetry_tx_fn tx,
                           void *tx_user,
                           const uint8_t uid[AM_PARAMS_UID_SIZE])
{
    if (t == NULL) {
        return RM_ERR_PARAM;
    }
    memset(t, 0, sizeof(*t));
    t->hal = hal;
    t->params = params;
    t->tx = tx;
    t->tx_user = tx_user;
    t->start_ms = am_hal_now_ms(hal);
    t->last_scaled_ms = t->start_ms;
    if (uid != NULL) {
        memcpy(t->uid, uid, AM_PARAMS_UID_SIZE);
        t->has_uid = true;
    } else if ((hal != NULL) && (hal->uid_read != NULL)) {
        if (hal->uid_read(hal->ctx, t->uid) == RM_OK) {
            t->has_uid = true;
        }
    }
    return RM_OK;
}

rm_err_t am_telemetry_on_dma(am_telemetry_t *t, uint32_t now_ms,
                             const uint16_t means[4], float scaled_delta)
{
    uint8_t raw[8];
    uint8_t scaled[4];
    uint8_t ch;
    rm_err_t err;

    if ((t == NULL) || (means == NULL)) {
        return RM_ERR_PARAM;
    }
    for (ch = 0u; ch < 4u; ++ch) {
        rm_put_le16(&raw[2u * (size_t)ch], means[ch]);
    }
    err = am_telemetry_raw(t, AM_CAN_ID_DMA, raw, sizeof(raw));
    if (err != RM_OK) {
        return err;
    }

    if ((scaled_delta == scaled_delta) &&
        ((uint32_t)(now_ms - t->last_scaled_ms) >
         AM_TELEMETRY_SCALED_PERIOD_MS)) {
        rm_put_le_f32(scaled, scaled_delta);
        t->last_scaled_ms = now_ms;
        return am_telemetry_raw(t, AM_CAN_ID_DMA_SCALED, scaled,
                                sizeof(scaled));
    }
    return RM_OK;
}

rm_err_t am_telemetry_report_attack(am_telemetry_t *t, uint8_t channel,
                                    uint8_t state)
{
    (void)channel;
    (void)state;
    if (t == NULL) {
        return RM_ERR_PARAM;
    }
    /* Reference 0x150 is a zero-length raw event. */
    return am_telemetry_raw(t, AM_CAN_ID_ATTACK, NULL, 0u);
}

rm_err_t am_telemetry_report_startup(am_telemetry_t *t, uint8_t state)
{
    if (t == NULL) {
        return RM_ERR_PARAM;
    }
    return am_telemetry_raw(t, AM_CAN_ID_STARTUP, &state, 1u);
}

static rm_err_t am_telemetry_uid_step(am_telemetry_t *t)
{
    uint8_t out[AM_PARAMS_UID_SIZE + 1u];
    uint32_t base;

    if (!t->has_uid) {
        return RM_ERR_STATE;
    }
    memcpy(out, t->uid, AM_PARAMS_UID_SIZE);
    out[AM_PARAMS_UID_SIZE] = rm_crc8_calc(t->uid, AM_PARAMS_UID_SIZE,
                                           (uint8_t)RM_CRC8_SEED);
    /* Reference raw UID: extended 29-bit ID
     * (0x240+group)<<18 | (channel&3)<<16 | fragment_index.  Channel 0 is
     * used for the AM. */
    base = (((uint32_t)AM_CAN_ID_UID_BASE + (uint32_t)t->uid_tx_type) &
            AM_UID_CAN_ID_FIELD_MASK)
           << AM_UID_CAN_ID_FIELD_SHIFT;
    if (t->uid_tx_stage == 1u) {
        rm_err_t err = am_telemetry_raw(t, base, out, 8u);

        if (err != RM_OK) {
            return err;
        }
        t->uid_tx_stage = 2u;
    }
    if (t->uid_tx_stage == 2u) {
        rm_err_t err = am_telemetry_raw(t, base | 1u, &out[8],
                                        sizeof(out) - 8u);

        if (err != RM_OK) {
            return err;
        }
        t->uid_tx_stage = 0u;
    }
    return RM_OK;
}

rm_err_t am_telemetry_send_uid(am_telemetry_t *t, uint8_t robot_type)
{
    if (t == NULL) {
        return RM_ERR_PARAM;
    }
    if (!t->has_uid) {
        return RM_ERR_STATE;
    }
    t->uid_tx_type = robot_type;
    t->uid_tx_stage = 1u;
    return am_telemetry_uid_step(t);
}

rm_err_t am_telemetry_send_led_status(am_telemetry_t *t)
{
    uint8_t value;

    if (t == NULL) {
        return RM_ERR_PARAM;
    }
    value = (t->params != NULL)
                ? (uint8_t)(t->params->record.group + 1u)
                : 1u;
    return am_telemetry_raw(t, AM_CAN_ID_LED_STATUS, &value, 1u);
}

rm_err_t am_telemetry_send_led_frame(am_telemetry_t *t, uint16_t cmd,
                                     const uint8_t *payload, size_t len)
{
    if (t == NULL) {
        return RM_ERR_PARAM;
    }
    if (((payload == NULL) && (len != 0u)) || (len > 0x200u)) {
        return RM_ERR_LEN;
    }
    if ((cmd != AM_CAN_ID_LED_FRAME_START) &&
        (cmd != AM_CAN_ID_LED_FRAME_DATA) &&
        (cmd != AM_CAN_ID_LED_FRAME_END) && (cmd != AM_CAN_ID_LED_ERROR)) {
        return RM_ERR_UNSUPPORTED;
    }
    return am_telemetry_tx(t, cmd, payload, len);
}

rm_err_t am_telemetry_send_error(am_telemetry_t *t, const uint8_t *data,
                                 size_t len, uint32_t delay_ms)
{
    if (t == NULL) {
        return RM_ERR_PARAM;
    }
    if ((data == NULL) || (len == 0u) || (len > AM_TELEMETRY_ERROR_MAX)) {
        return RM_ERR_LEN;
    }
    if (t->tx == NULL) {
        return RM_ERR_UNSUPPORTED;
    }
    if (delay_ms == 0u) {
        return am_telemetry_tx(t, AM_CAN_ID_ERROR_REPORT, data, len);
    }
    if (delay_ms < 100u) {
        delay_ms = 100u; /* reference clamps 1..99 to 100 ms */
    }
    memcpy(t->error_data, data, len);
    t->error_len = (uint8_t)len;
    t->error_cmd = AM_CAN_ID_ERROR_REPORT;
    t->error_due_ms = am_hal_now_ms(t->hal) + delay_ms;
    t->error_pending = true;
    return RM_OK;
}

static size_t am_telemetry_hex(char *out, uint8_t value)
{
    static const char hex[] = "0123456789ABCDEF";

    out[0] = hex[value >> 4u];
    out[1] = hex[value & 0x0Fu];
    return 2u;
}

rm_err_t am_telemetry_send_error_log(am_telemetry_t *t, uint8_t code,
                                     const uint8_t *detail, size_t len)
{
    char text[8u + (AM_TELEMETRY_ERROR_MAX * 3u)];
    size_t pos = 0u;
    size_t i;

    if (t == NULL) {
        return RM_ERR_PARAM;
    }
    if ((detail == NULL) && (len != 0u)) {
        return RM_ERR_PARAM;
    }
    if (len > AM_TELEMETRY_ERROR_MAX) {
        return RM_ERR_LEN;
    }
    text[pos] = 'e';
    pos++;
    text[pos] = 'r';
    pos++;
    text[pos] = 'r';
    pos++;
    text[pos] = ' ';
    pos++;
    pos += am_telemetry_hex(&text[pos], code);
    for (i = 0u; i < len; ++i) {
        text[pos] = ' ';
        pos++;
        pos += am_telemetry_hex(&text[pos], detail[i]);
    }
    return am_telemetry_tx(t, AM_CAN_ID_ERROR_LOG,
                           (const uint8_t *)text, pos);
}

rm_err_t am_telemetry_send_error_text(am_telemetry_t *t, const uint8_t *text,
                                      size_t len)
{
    if ((t == NULL) || ((text == NULL) && (len != 0u))) {
        return RM_ERR_PARAM;
    }
    if (t->tx == NULL) {
        return RM_ERR_UNSUPPORTED;
    }
    return am_telemetry_tx(t, AM_CAN_ID_ERROR_LOG, text, len);
}

rm_err_t am_telemetry_tick(am_telemetry_t *t, uint32_t now_ms)
{
    if (t == NULL) {
        return RM_ERR_PARAM;
    }
    /* A startup UID fragment rejected by a full mailbox is retried here; the
     * stage counter prevents duplicating a fragment that was already sent. */
    if (t->uid_tx_stage != 0u) {
        (void)am_telemetry_uid_step(t);
    }
    if (t->error_pending &&
        ((int32_t)(now_ms - t->error_due_ms) >= 0)) {
        rm_err_t err = am_telemetry_tx(t, t->error_cmd, t->error_data,
                                       t->error_len);
        if (err != RM_OK) {
            return err;
        }
        t->error_pending = false;
    }
    if (!t->status_sent &&
        ((uint32_t)(now_ms - t->start_ms) >=
         AM_TELEMETRY_STATUS_DELAY_MS)) {
        rm_err_t err = am_telemetry_send_led_status(t);
        if ((err != RM_OK) && (err != RM_ERR_UNSUPPORTED)) {
            return err;
        }
        t->status_sent = true;
    }
    return RM_OK;
}
