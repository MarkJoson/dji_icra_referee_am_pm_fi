#ifndef AM_TELEMETRY_H
#define AM_TELEMETRY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "am/am_hal.h"
#include "am/am_params.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * AM telemetry and event scheduling (reports/AM_report.md 7.2).
 *
 * Raw CAN telemetry (payload <= 8 bytes) goes straight to am_hal.can_send:
 *   0x100      4 x u16 channel averages, every DMA half/full
 *   0x152      scaled delta f32, at most every 500 ms
 *   0x150      attack event, {channel, state}
 *   0x151      startup event, {state}
 *   0x240+type 12-byte UID + CRC8, fragmented as 8 + 5 bytes
 *   0x350      LED startup status (robot group + 1), once, 500 ms after init
 *
 * Protocol-framed telemetry (payload can exceed 8 bytes, encryption framed by
 * the common stack) is injected through am_telemetry_tx_fn:
 *   0x100B/0x100C/0x100D  LED effect frames
 *   0x1102                LED/error indication
 *   0x1101                error report (queued, sent at the requested delay)
 *   0x2C                  textual error log
 *
 * The periodic scheduling here is deliberately minimal: 0x100 on every DMA
 * event, 0x152 rate-limited to 500 ms, 0x350 once after 500 ms, and a single
 * pending 0x1101 error with a due time.  The integration layer owns the
 * phase offsets of the original RTX timer slots.
 */

#define AM_CAN_ID_DMA 0x0100u
#ifndef AM_CAN_ID_ATTACK
#define AM_CAN_ID_ATTACK 0x0150u
#endif
#ifndef AM_CAN_ID_STARTUP
#define AM_CAN_ID_STARTUP 0x0151u
#endif
#define AM_CAN_ID_DMA_SCALED 0x0152u
#define AM_CAN_ID_UID_BASE 0x0240u
#define AM_CAN_ID_LED_STATUS 0x0350u
#define AM_CAN_ID_ERROR_LOG 0x002Cu
#define AM_CAN_ID_LED_FRAME_START 0x100Bu
#define AM_CAN_ID_LED_FRAME_DATA 0x100Cu
#define AM_CAN_ID_LED_FRAME_END 0x100Du
#define AM_CAN_ID_ERROR_REPORT 0x1101u
#define AM_CAN_ID_LED_ERROR 0x1102u
/* Raw CAN event of the auto-addressing calibration: one per completed step,
 * zero payload. */
#define AM_CAN_ID_CALIB_NOTIFY 0x0250u

/* Extended CAN id packing for the UID report: (base + type) fills the 11-bit
 * id field, shifted into the 29-bit layout the HAL expects. */
#define AM_UID_CAN_ID_FIELD_MASK 0x7FFu
#define AM_UID_CAN_ID_FIELD_SHIFT 18u

/* Reference receiver types for the framed telemetry destinations:
 * LED bursts go to 0x83/0, 0x1101 to 0x80/0 and the 0x2C error log to 0x82/0. */
#define AM_RX_TYPE_LED_FRAME 0x83u
#define AM_RX_TYPE_ERROR_REPORT 0x80u
#define AM_RX_TYPE_ERROR_LOG 0x82u

#define AM_TELEMETRY_SCALED_PERIOD_MS 500u
#define AM_TELEMETRY_STATUS_DELAY_MS 500u
#define AM_TELEMETRY_ERROR_MAX 8u

typedef rm_err_t (*am_telemetry_tx_fn)(void *user, uint16_t cmd,
                                       const uint8_t *data, size_t len);

typedef struct am_telemetry {
    const am_hal_t *hal;
    const am_params_t *params;
    am_telemetry_tx_fn tx;
    void *tx_user;

    uint8_t uid[AM_PARAMS_UID_SIZE];
    bool has_uid;
    uint8_t uid_tx_stage; /* 0 idle, 1 first fragment, 2 second fragment */
    uint8_t uid_tx_type;
    uint32_t start_ms;
    uint32_t last_scaled_ms;
    bool status_sent;

    bool error_pending;
    uint32_t error_due_ms;
    uint16_t error_cmd;
    uint8_t error_len;
    uint8_t error_data[AM_TELEMETRY_ERROR_MAX];
} am_telemetry_t;

rm_err_t am_telemetry_init(am_telemetry_t *t, const am_hal_t *hal,
                           const am_params_t *params, am_telemetry_tx_fn tx,
                           void *tx_user,
                           const uint8_t uid[AM_PARAMS_UID_SIZE]);

/* DMA half/full report: 0x100 always, 0x152 at most every 500 ms. */
rm_err_t am_telemetry_on_dma(am_telemetry_t *t, uint32_t now_ms,
                             const uint16_t means[4], float scaled_delta);

rm_err_t am_telemetry_report_attack(am_telemetry_t *t, uint8_t channel,
                                    uint8_t state);
rm_err_t am_telemetry_report_startup(am_telemetry_t *t, uint8_t state);
rm_err_t am_telemetry_send_uid(am_telemetry_t *t, uint8_t robot_type);
rm_err_t am_telemetry_send_led_status(am_telemetry_t *t);
rm_err_t am_telemetry_send_led_frame(am_telemetry_t *t, uint16_t cmd,
                                     const uint8_t *payload, size_t len);

/* Queue 0x1101; it is emitted by am_telemetry_tick() once due_ms passes. */
rm_err_t am_telemetry_send_error(am_telemetry_t *t, const uint8_t *data,
                                 size_t len, uint32_t delay_ms);
/* Build a short "err XX ..." log and send it as 0x2C. */
rm_err_t am_telemetry_send_error_log(am_telemetry_t *t, uint8_t code,
                                     const uint8_t *detail, size_t len);
/* Send an already formatted 0x2C text log. */
rm_err_t am_telemetry_send_error_text(am_telemetry_t *t, const uint8_t *text,
                                      size_t len);

/* Periodic work: pending error flush and the one-shot 0x350 status. */
rm_err_t am_telemetry_tick(am_telemetry_t *t, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif /* AM_TELEMETRY_H */
