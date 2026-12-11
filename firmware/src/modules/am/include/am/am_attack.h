#ifndef AM_ATTACK_H
#define AM_ATTACK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "am/am_fft.h"
#include "am/am_hal.h"
#include "am/am_params.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Armor hit detection (reconstruction of AM Attack_Detect 0x08005BBC,
 * variance detector 0x0800D96C, debounce 0x0800BA08/0x0800BA80).
 *
 * Pipeline (500 ms period):
 *   1. four ADC channels, 512 samples each, kept in a rolling window;
 *   2. per channel: x[i] = (raw[i] - baseline) * scale, track max/min and
 *      the mean absolute deviation, then a 512-point real FFT;
 *   3. if the mean absolute deviation averaged over channels is above the
 *      configured threshold, compare every channel against every other:
 *        - max[ch] > 10*max[other] && max[ch] > 100.0   -> +2
 *        - min[ch] < 3*min[other] && min[ch] < -50.0   -> +1
 *        - bins[ch][0] > 10*bins[other][0]
 *          or bins[ch][31] > 10*bins[other][31]        -> +1
 *      a score >= 5 feeds the debounce state; otherwise all channels are
 *      released by one step;
 *   4. slow variance detector (100 ms period): per-channel mean and
 *      variance; a quiet channel whose mean drifts more than 3 counts from
 *      its baseline for more than 10 consecutive scans updates the baseline
 *      and, when the new mean exceeds 3600 counts, feeds the same debounce;
 *   5. debounce: six hits (counter > 5) latch state 2, persist
 *      armor_state[ch] = 2 and emit event 0x150; release decrements only a
 *      state-1 channel and returns it to idle at zero.  A latched state 2
 *      requires an explicit am_attack_reset().
 *
 * Constants are taken from reports/AM_report.md 6.2 and the disassembly
 * (0x08006410..0x0800642C, 0x0800BA08, 0x0800D96C).  The variance mean
 * trigger is computed as mean > 3600 instead of the original unsigned
 * (mean - 0xA28) > 0x3E8 wrap-around; this is recorded as an inferred fix.
 */

#define AM_ATTACK_CHANNELS 4u
#define AM_ATTACK_SAMPLES AM_FFT_MAX_SIZE
#define AM_ATTACK_PERIOD_MS 500u
#define AM_ATTACK_VARIANCE_PERIOD_MS 100u

#define AM_ATTACK_SCORE_THRESHOLD 5u
#define AM_ATTACK_DEBOUNCE_LIMIT 5u /* trigger on the 6th consecutive hit */
#define AM_ATTACK_RATIO_STRONG 10.0f
#define AM_ATTACK_ABS_STRONG 100.0f
#define AM_ATTACK_RATIO_WEAK 3.0f
#define AM_ATTACK_ABS_WEAK (-50.0f)
#define AM_ATTACK_LOW_BIN_RATIO 10.0f
#define AM_ATTACK_LOW_BIN_LAST (AM_FFT_BIN_COUNT - 1u)

#define AM_ATTACK_VARIANCE_MEAN_DELTA 3u
#define AM_ATTACK_VARIANCE_COUNT_LIMIT 10u
#define AM_ATTACK_VARIANCE_QUIET_FACTOR 1.5f
#define AM_ATTACK_VARIANCE_HIT_MEAN 3600u /* 0xA28 + 0x3E8 */
#define AM_ATTACK_VARIANCE_HIT_MEAN_LOW 2600u /* 0xA28 - 0x3E8; unsigned wrap branch */

#ifndef AM_CAN_ID_ATTACK
#define AM_CAN_ID_ATTACK 0x150u
#endif
#ifndef AM_CAN_ID_STARTUP
#define AM_CAN_ID_STARTUP 0x151u
#endif

typedef void (*am_attack_event_cb_t)(void *user, uint16_t can_id,
                                     const uint8_t *data, uint8_t len);

typedef struct am_attack_channel {
    uint16_t baseline;     /* slow mean baseline (counts)                 */
    uint16_t drift_count;  /* consecutive slow-variance drift scans       */
    uint8_t state;         /* 0 idle, 1 counting, 2 latched               */
    uint8_t count;         /* debounce counter                            */
    uint8_t peak_bin;      /* strongest FFT bin of the last frame         */
    uint8_t reserved;
    float score;           /* last differential score                     */
    float mean_abs;        /* mean |raw - baseline| * scale               */
    float max_value;       /* max of the scaled time-domain frame         */
    float min_value;       /* min of the scaled time-domain frame         */
    float bins[AM_FFT_BIN_COUNT];
} am_attack_channel_t;

typedef struct am_attack {
    const am_hal_t *hal;
    am_params_t *params;
    am_attack_event_cb_t event_cb;
    void *event_user;

    uint16_t ring[AM_ATTACK_CHANNELS][AM_ATTACK_SAMPLES];
    float work[AM_ATTACK_SAMPLES];
    /* Seqlock: the DMA half/full handlers bump this around each ring update;
     * the 500 ms analysis retries when a block landed mid-computation so a
     * four-channel decision never mixes two DMA batches. */
    volatile uint32_t sample_seq;
    float bins_snapshot[AM_ATTACK_CHANNELS][AM_FFT_BIN_COUNT];

    uint32_t last_process_ms;
    uint32_t last_variance_ms;
    uint8_t active_count;
    uint8_t loaded_mask;
    bool baseline_valid;
    /* Written by the DMA ISR and re-checked after taking sample_seq; keep it
     * volatile so the compiler cannot hoist the second read. */
    volatile bool has_samples;
    bool started;
    am_attack_channel_t channel[AM_ATTACK_CHANNELS];
} am_attack_t;

rm_err_t am_attack_init(am_attack_t *a, const am_hal_t *hal,
                        am_params_t *params);
void am_attack_set_event_cb(am_attack_t *a, am_attack_event_cb_t cb,
                            void *user);

/* ISR entry: append n samples per channel (channel-major stride n) to the
 * rolling 512-sample window.  half reports which DMA half completed. */
/* Load a contiguous subset of channels (DMA half = channels 0..1, full =
 * channels 2..3 in the original 4x512 channel-major buffer). */
rm_err_t am_attack_on_channel_block(am_attack_t *a, const uint16_t *samples,
                                    size_t samples_per_ch, uint8_t first_ch,
                                    uint8_t channels);

rm_err_t am_attack_on_samples(am_attack_t *a, const uint16_t *samples,
                              size_t samples_per_ch, bool half);

/* Task entry: runs the 500 ms detection and 100 ms variance scan when due. */
rm_err_t am_attack_tick(am_attack_t *a, uint32_t now_ms);

/* Drop debounce/baseline state (does not touch persistent armor counters). */
void am_attack_reset(am_attack_t *a);

/* Emit one startup event 0x151. */
rm_err_t am_attack_emit_startup(am_attack_t *a, uint8_t state);

const am_attack_channel_t *am_attack_channel_state(const am_attack_t *a,
                                                   uint8_t ch);
uint8_t am_attack_active_count(const am_attack_t *a);

#ifdef __cplusplus
}
#endif

#endif /* AM_ATTACK_H */
