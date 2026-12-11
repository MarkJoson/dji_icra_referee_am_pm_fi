#include "am/am_attack.h"

#include <string.h>

static float am_attack_abs(float v)
{
    return (v < 0.0f) ? -v : v;
}

static void am_attack_emit(am_attack_t *a, uint16_t can_id,
                           const uint8_t *data, uint8_t len)
{
    if ((a != NULL) && (a->event_cb != NULL)) {
        a->event_cb(a->event_user, can_id, data, len);
    }
}

static void am_attack_release(am_attack_t *a, uint8_t ch)
{
    am_attack_channel_t *c = &a->channel[ch];

    if (c->state != 1u) {
        return;
    }
    if (c->count > 0u) {
        c->count--;
    }
    if (c->count == 0u) {
        c->state = 0u;
        if (a->active_count > 0u) {
            a->active_count--;
        }
    }
}

static void am_attack_release_all(am_attack_t *a)
{
    uint8_t ch;

    for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
        am_attack_release(a, ch);
    }
}

static void am_attack_hit(am_attack_t *a, uint8_t ch)
{
    am_attack_channel_t *c = &a->channel[ch];
    uint8_t previous = c->state;
    uint8_t payload[2];

    if (c->state == 0u) {
        if (a->active_count < 0xFFu) {
            a->active_count++;
        }
    }
    if (c->count < 0xFFu) {
        c->count++;
    }
    if (c->count <= AM_ATTACK_DEBOUNCE_LIMIT) {
        c->state = 1u;
    } else {
        c->state = 2u;
    }

    if ((previous != 2u) && (c->state == 2u)) {
        if ((a->params != NULL) &&
            (am_params_armor_state(a->params, ch) != 2u)) {
            am_params_set_armor_state(a->params, ch, 2u);
            (void)am_params_save(a->params);
        }
        payload[0] = ch;
        payload[1] = 2u;
        am_attack_emit(a, AM_CAN_ID_ATTACK, payload, 2u);
    }
}

static bool am_attack_init_baseline(am_attack_t *a, uint32_t seq)
{
    uint16_t baseline[AM_ATTACK_CHANNELS];
    uint8_t ch;
    size_t i;

    for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
        uint32_t sum = 0u;
        for (i = 0u; i < AM_ATTACK_SAMPLES; ++i) {
            sum += a->ring[ch][i];
        }
        baseline[ch] = (uint16_t)(sum >> 9u);
    }
    if (a->sample_seq != seq) {
        return false; /* a DMA block landed while the window was read */
    }
    for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
        a->channel[ch].baseline = baseline[ch];
    }
    a->baseline_valid = true;
    return true;
}

static rm_err_t am_attack_process(am_attack_t *a)
{
    float mean_abs[AM_ATTACK_CHANNELS];
    float max_value[AM_ATTACK_CHANNELS];
    float min_value[AM_ATTACK_CHANNELS];
    uint8_t peak_bin[AM_ATTACK_CHANNELS];
    uint32_t seq = a->sample_seq;
    float avg = 0.0f;
    uint8_t ch;
    size_t i;
    bool any_hit = false;

    /* Re-check after taking the sequence: a half block that landed between
     * tick()'s check and this read has already restored an even sequence but
     * left the four-channel window incomplete. */
    if (!a->has_samples) {
        return RM_ERR_BUSY;
    }
    if (!a->baseline_valid) {
        return am_attack_init_baseline(a, seq) ? RM_OK : RM_ERR_BUSY;
    }

    for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
        am_attack_channel_t *c = &a->channel[ch];
        float scale = am_params_channel_scale(a->params, ch);
        float offset = am_params_channel_offset(a->params, ch);
        float base = (float)c->baseline + offset;
        float sum_abs = 0.0f;
        float vmax = -1.0e30f;
        float vmin = 1.0e30f;
        float peak = -1.0f;
        size_t peak_index = 0u;

        if (scale == 0.0f) {
            scale = 1.0f; /* an unset scale must not mute a channel */
        }

        for (i = 0u; i < AM_ATTACK_SAMPLES; ++i) {
            float v = ((float)a->ring[ch][i] - base) * scale;
            a->work[i] = v;
            sum_abs += am_attack_abs(v);
            if (v > vmax) {
                vmax = v;
            }
            if (v < vmin) {
                vmin = v;
            }
        }
        mean_abs[ch] = sum_abs / (float)AM_ATTACK_SAMPLES;
        max_value[ch] = vmax;
        min_value[ch] = vmin;

        if (am_fft_compute(a->work, AM_ATTACK_SAMPLES,
                           a->bins_snapshot[ch], AM_FFT_BIN_COUNT) != RM_OK) {
            return RM_ERR_HW;
        }
        for (i = 0u; i < AM_FFT_BIN_COUNT; ++i) {
            if (a->bins_snapshot[ch][i] > peak) {
                peak = a->bins_snapshot[ch][i];
                peak_index = i;
            }
        }
        peak_bin[ch] = (uint8_t)peak_index;
        avg += mean_abs[ch];
    }
    /* A half/full block that arrived during the scan invalidates the whole
     * decision; retry from tick() without touching hit state or reported
     * spectra. */
    if (a->sample_seq != seq) {
        return RM_ERR_BUSY;
    }
    for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
        am_attack_channel_t *c = &a->channel[ch];

        memcpy(c->bins, a->bins_snapshot[ch], sizeof(c->bins));
        c->peak_bin = peak_bin[ch];
        c->mean_abs = mean_abs[ch];
        c->max_value = max_value[ch];
        c->min_value = min_value[ch];
    }
    avg *= 0.25f;

    if (avg <= am_params_threshold(a->params)) {
        am_attack_release_all(a);
        return RM_OK;
    }

    for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
        uint8_t other;
        uint8_t score = 0u;

        for (other = 0u; other < AM_ATTACK_CHANNELS; ++other) {
            if (other == ch) {
                continue;
            }
            if ((max_value[ch] > (AM_ATTACK_RATIO_STRONG * max_value[other])) &&
                (max_value[ch] > AM_ATTACK_ABS_STRONG)) {
                score = (uint8_t)(score + 2u);
            } else if ((min_value[ch] <
                        (AM_ATTACK_RATIO_WEAK * min_value[other])) &&
                       (min_value[ch] < AM_ATTACK_ABS_WEAK)) {
                score = (uint8_t)(score + 1u);
            } else if ((a->channel[ch].bins[0] >
                        (AM_ATTACK_LOW_BIN_RATIO * a->channel[other].bins[0])) ||
                       (a->channel[ch].bins[AM_ATTACK_LOW_BIN_LAST] >
                        (AM_ATTACK_LOW_BIN_RATIO *
                         a->channel[other].bins[AM_ATTACK_LOW_BIN_LAST]))) {
                score = (uint8_t)(score + 1u);
            }
        }

        a->channel[ch].score = (float)score;
        if (score >= AM_ATTACK_SCORE_THRESHOLD) {
            am_attack_hit(a, ch);
            any_hit = true;
        }
    }

    if (!any_hit) {
        am_attack_release_all(a);
    }
    return RM_OK;
}

static bool am_attack_variance_scan(am_attack_t *a)
{
    uint32_t sum[AM_ATTACK_CHANNELS] = {0u};
    uint32_t square[AM_ATTACK_CHANNELS] = {0u};
    uint32_t variance[AM_ATTACK_CHANNELS] = {0u};
    uint16_t mean[AM_ATTACK_CHANNELS] = {0u};
    uint32_t seq = a->sample_seq;
    float quiet;
    uint8_t ch;
    size_t i;

    if (!a->has_samples) {
        return false;
    }
    for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
        for (i = 0u; i < AM_ATTACK_SAMPLES; ++i) {
            sum[ch] += a->ring[ch][i];
        }
        mean[ch] = (uint16_t)(sum[ch] >> 9u);
    }
    for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
        for (i = 0u; i < AM_ATTACK_SAMPLES; ++i) {
            int32_t d = (int32_t)a->ring[ch][i] - (int32_t)mean[ch];
            square[ch] += (uint32_t)(d * d);
        }
        variance[ch] = square[ch] >> 9u;
    }
    if (a->sample_seq != seq) {
        return false; /* retry once the DMA block settles */
    }

    quiet = AM_ATTACK_VARIANCE_QUIET_FACTOR *
            am_params_variance_threshold(a->params);

    for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
        am_attack_channel_t *c = &a->channel[ch];
        int32_t diff;

        if ((float)variance[ch] >= quiet) {
            c->drift_count = 0u;
            continue;
        }
        diff = (int32_t)mean[ch] - (int32_t)c->baseline;
        if (diff < 0) {
            diff = -diff;
        }
        if (diff <= (int32_t)AM_ATTACK_VARIANCE_MEAN_DELTA) {
            c->drift_count = 0u;
            continue;
        }
        if (c->drift_count < UINT16_MAX) {
            c->drift_count++;
        }
        if (c->drift_count > AM_ATTACK_VARIANCE_COUNT_LIMIT) {
            c->baseline = mean[ch];
            c->drift_count = 0u;
            if ((mean[ch] > AM_ATTACK_VARIANCE_HIT_MEAN) ||
                (mean[ch] < AM_ATTACK_VARIANCE_HIT_MEAN_LOW)) {
                am_attack_hit(a, ch);
            }
        }
    }
    return true;
}

rm_err_t am_attack_init(am_attack_t *a, const am_hal_t *hal,
                        am_params_t *params)
{
    if ((a == NULL) || (params == NULL)) {
        return RM_ERR_PARAM;
    }
    memset(a, 0, sizeof(*a));
    a->hal = hal;
    a->params = params;
    return RM_OK;
}

void am_attack_set_event_cb(am_attack_t *a, am_attack_event_cb_t cb,
                            void *user)
{
    if (a != NULL) {
        a->event_cb = cb;
        a->event_user = user;
    }
}

rm_err_t am_attack_on_channel_block(am_attack_t *a, const uint16_t *samples,
                                    size_t samples_per_ch, uint8_t first_ch,
                                    uint8_t channels)
{
    size_t keep;
    uint8_t k;

    if ((a == NULL) || (samples == NULL)) {
        return RM_ERR_PARAM;
    }
    if ((samples_per_ch == 0u) || (samples_per_ch > AM_ATTACK_SAMPLES) ||
        (channels == 0u) ||
        ((unsigned)first_ch + (unsigned)channels > AM_ATTACK_CHANNELS)) {
        return RM_ERR_LEN;
    }
    ++a->sample_seq; /* odd while the ring is being updated */
    keep = AM_ATTACK_SAMPLES - samples_per_ch;
    for (k = 0u; k < channels; ++k) {
        uint8_t ch = (uint8_t)(first_ch + k);
        uint16_t *dst = a->ring[ch];
        const uint16_t *src = samples + ((size_t)k * samples_per_ch);

        if (keep > 0u) {
            memmove(dst, dst + samples_per_ch,
                    keep * sizeof(uint16_t));
        }
        memcpy(dst + keep, src, samples_per_ch * sizeof(uint16_t));
    }
    {
        uint8_t mask = (uint8_t)((1u << channels) - 1u);

        if (first_ch == 0u) {
            a->loaded_mask = (uint8_t)(mask << first_ch);
        } else {
            a->loaded_mask |= (uint8_t)(mask << first_ch);
        }
    }
    a->has_samples = (a->loaded_mask == ((1u << AM_ATTACK_CHANNELS) - 1u));
    ++a->sample_seq;
    return RM_OK;
}

rm_err_t am_attack_on_samples(am_attack_t *a, const uint16_t *samples,
                              size_t samples_per_ch, bool half)
{
    RM_UNUSED(half);
    return am_attack_on_channel_block(a, samples, samples_per_ch, 0u,
                                      AM_ATTACK_CHANNELS);
}

rm_err_t am_attack_tick(am_attack_t *a, uint32_t now_ms)
{
    rm_err_t err = RM_OK;

    if (a == NULL) {
        return RM_ERR_PARAM;
    }
    if (!a->has_samples) {
        return RM_OK;
    }

    if (!a->started ||
        ((uint32_t)(now_ms - a->last_process_ms) >= AM_ATTACK_PERIOD_MS)) {
        err = am_attack_process(a);
        if (err == RM_ERR_BUSY) {
            return RM_OK; /* DMA window changed mid-scan; retry next poll */
        }
        a->started = true;
        a->last_process_ms = now_ms;
        if (err != RM_OK) {
            return err;
        }
    }

    if ((uint32_t)(now_ms - a->last_variance_ms) >=
        AM_ATTACK_VARIANCE_PERIOD_MS) {
        if (am_attack_variance_scan(a)) {
            a->last_variance_ms = now_ms;
        }
    }
    return RM_OK;
}

void am_attack_reset(am_attack_t *a)
{
    uint8_t ch;

    if (a == NULL) {
        return;
    }
    for (ch = 0u; ch < AM_ATTACK_CHANNELS; ++ch) {
        am_attack_channel_t *c = &a->channel[ch];
        c->state = 0u;
        c->count = 0u;
        c->drift_count = 0u;
        c->score = 0.0f;
    }
    a->active_count = 0u;
    a->baseline_valid = false;
    a->has_samples = false;
    a->started = false;
    a->last_process_ms = 0u;
    a->last_variance_ms = 0u;
}

rm_err_t am_attack_emit_startup(am_attack_t *a, uint8_t state)
{
    uint8_t payload[1];

    if (a == NULL) {
        return RM_ERR_PARAM;
    }
    payload[0] = state;
    am_attack_emit(a, AM_CAN_ID_STARTUP, payload, 1u);
    return RM_OK;
}

const am_attack_channel_t *am_attack_channel_state(const am_attack_t *a,
                                                   uint8_t ch)
{
    if ((a == NULL) || (ch >= AM_ATTACK_CHANNELS)) {
        return NULL;
    }
    return &a->channel[ch];
}

uint8_t am_attack_active_count(const am_attack_t *a)
{
    if (a == NULL) {
        return 0u;
    }
    return a->active_count;
}
