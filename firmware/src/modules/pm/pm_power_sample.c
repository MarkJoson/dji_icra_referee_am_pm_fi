#include "pm/pm_power_sample.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define PM_CAL_SCALE_MIN 0.001f
#define PM_CAL_SCALE_MAX 0.05f
#define PM_CAL_BIAS_LIMIT 1.0f
#define PM_OC_DEFAULT_VALUE 0.0f
#define PM_OC_DEFAULT_BIAS 15.0f
#define PM_OC_DEFAULT_THRESHOLD 1.0e8f

static float pm_cube(float v)
{
    return (v * v) * v;
}

void pm_power_calib_defaults(pm_power_calib_t *cal)
{
    if (cal == NULL) {
        return;
    }
    cal->current_scale = 0.00806f;
    cal->current_bias = 0.0f;
    cal->voltage_scale = 0.00886f;
    cal->voltage_bias = 0.0f;
    cal->big_current_scale = 0.0813f;
    cal->big_current_bias = 0.0f;
    cal->overload_threshold = 1.0e8f;
    cal->default_threshold = 15.0f;
}

void pm_power_sample_init(pm_power_sample_t *ps, const pm_hal_t *hal,
                          pm_output_t *out)
{
    unsigned i;

    if (ps == NULL) {
        return;
    }
    (void)memset(ps, 0, sizeof(*ps));
    ps->hal = hal;
    ps->out = out;
    for (i = 0u; i < PM_POWER_CHANNELS; ++i) {
        pm_power_calib_defaults(&ps->cal[i]);
        ps->overcurrent[i].value = PM_OC_DEFAULT_VALUE;
        ps->overcurrent[i].bias = PM_OC_DEFAULT_BIAS;
        ps->overcurrent[i].threshold = PM_OC_DEFAULT_THRESHOLD;
        ps->overcurrent[i].latched = 0u;
    }
}

void pm_power_sample_bind_output(pm_power_sample_t *ps, pm_output_t *out)
{
    if (ps != NULL) {
        ps->out = out;
    }
}

static void pm_power_avg_push(pm_power_avg_t *avg, uint16_t sample)
{
    if (avg->index >= PM_AVG_WINDOW) {
        avg->index = 0u;
    }
    avg->sum -= (uint32_t)avg->samples[avg->index];
    avg->samples[avg->index] = sample;
    avg->sum += (uint32_t)sample;
    avg->index = (avg->index + 1u) % PM_AVG_WINDOW;
    avg->average = (float)avg->sum / (float)PM_AVG_WINDOW;
}

static rm_err_t pm_power_fast_current(pm_power_sample_t *ps, unsigned ch)
{
    float raw_current;
    float corrected;
    uint8_t was_latched;
    rm_err_t rc = RM_OK;

    raw_current = (ps->cal[ch].big_current_scale * (float)ps->raw[ch + 6u]) +
                  ps->cal[ch].big_current_bias;
    if (ps->override[ch].flag != 0u) {
        /* Reference firmware uses the +0x08 slot of the override block here. */
        raw_current = ps->override[ch].voltage;
    }
    ps->values[(ch * 3u) + 2u] = raw_current;

    was_latched = ps->overcurrent[ch].latched;
    if (was_latched == 0u) {
        corrected = ps->overcurrent[ch].value +
                    (pm_cube(raw_current) - pm_cube(ps->overcurrent[ch].bias));
        if (corrected > 0.0f) {
            ps->overcurrent[ch].value = corrected;
            if (ps->overcurrent[ch].threshold < corrected) {
                ps->overcurrent[ch].latched = 1u;
            }
        }
    }
    if (ps->overcurrent[ch].latched != 0u) {
        uint8_t was_pending = ps->off_pending[ch];

        rc = pm_output_force_off(ps->out, ch);
        ps->off_pending[ch] = (rc != RM_OK) ? 1u : 0u;
        if ((was_pending != 0u) && (rc == RM_OK)) {
            ps->off_changed = 1u;
        }
        if (was_latched == 0u) {
            char msg[PM_HAL_LOG_MAX];
            (void)snprintf(msg, sizeof(msg),
                           "CH%d Trigger overload circuit protection!\r\n", (int)ch);
            (void)pm_hal_log(ps->hal, msg);
        }
    }
    return rc;
}

rm_err_t pm_power_sample_update(pm_power_sample_t *ps,
                                const uint16_t adc[PM_ADC_CHANNELS], size_t count)
{
    unsigned i;
    rm_err_t rc = RM_OK;
    rm_err_t one;

    if ((ps == NULL) || (adc == NULL) || (count < PM_ADC_CHANNELS)) {
        return RM_ERR_PARAM;
    }
    for (i = 0u; i < PM_ADC_CHANNELS; ++i) {
        ps->raw[i] = adc[i];
    }

    /* Fast protection runs for every channel even when one pin fails, so an
     * error on CH0 cannot leave CH1/CH2 energised. */
    for (i = 0u; i < PM_POWER_CHANNELS; ++i) {
        one = pm_power_fast_current(ps, i);
        if ((one != RM_OK) && (rc == RM_OK)) {
            rc = one;
        }
    }

    /* The reference skips the first averaged frame because the frame flag is
     * zero on entry and incremented at the end. */
    if (ps->frame_count != 0u) {
        for (i = 0u; i < PM_VOLTAGE_ADC_CHANNELS; ++i) {
            pm_power_avg_push(&ps->avg[i], ps->raw[i]);
        }
        ps->values[0] = ps->cal[0].current_bias +
                        (ps->avg[0].average * ps->cal[0].current_scale);
        ps->values[1] = ps->cal[0].voltage_bias +
                        (ps->avg[1].average * ps->cal[0].voltage_scale);
        ps->values[3] = ps->cal[1].current_bias +
                        (ps->avg[2].average * ps->cal[1].current_scale);
        ps->values[4] = ps->cal[1].voltage_bias +
                        (ps->avg[3].average * ps->cal[1].voltage_scale);
        ps->values[6] = ps->cal[2].current_bias +
                        (ps->avg[4].average * ps->cal[2].current_scale);
        ps->values[7] = ps->cal[2].voltage_bias +
                        (ps->avg[5].average * ps->cal[2].voltage_scale);
        ps->frame_count = 0u;
    }
    ps->frame_count++;
    return rc;
}

const float *pm_power_sample_values(const pm_power_sample_t *ps)
{
    return (ps == NULL) ? NULL : ps->values;
}

const uint16_t *pm_power_sample_raw(const pm_power_sample_t *ps)
{
    return (ps == NULL) ? NULL : ps->raw;
}

rm_err_t pm_power_sample_set_calib(pm_power_sample_t *ps, unsigned ch,
                                   const pm_power_calib_t *cal)
{
    if ((ps == NULL) || (cal == NULL) || (ch >= PM_POWER_CHANNELS)) {
        return RM_ERR_PARAM;
    }
    ps->cal[ch] = *cal;
    return RM_OK;
}

rm_err_t pm_power_sample_set_overcurrent(pm_power_sample_t *ps, unsigned ch,
                                         float value, float bias, float threshold)
{
    if ((ps == NULL) || (ch >= PM_POWER_CHANNELS)) {
        return RM_ERR_PARAM;
    }
    ps->overcurrent[ch].value = value;
    ps->overcurrent[ch].bias = bias;
    ps->overcurrent[ch].threshold = threshold;
    ps->overcurrent[ch].latched = 0u;
    ps->off_pending[ch] = 0u;
    return RM_OK;
}

rm_err_t pm_power_sample_set_override(pm_power_sample_t *ps, unsigned ch,
                                      bool enable, float current, float voltage)
{
    if ((ps == NULL) || (ch >= PM_POWER_CHANNELS)) {
        return RM_ERR_PARAM;
    }
    ps->override[ch].flag = enable ? 1u : 0u;
    ps->override[ch].current = current;
    ps->override[ch].voltage = voltage;
    return RM_OK;
}

bool pm_power_sample_is_latched(const pm_power_sample_t *ps, unsigned ch)
{
    if ((ps == NULL) || (ch >= PM_POWER_CHANNELS)) {
        return false;
    }
    return ps->overcurrent[ch].latched != 0u;
}

void pm_power_sample_clear_latch(pm_power_sample_t *ps, unsigned ch)
{
    unsigned i;

    if (ps == NULL) {
        return;
    }
    if (ch == PM_OUT_ALL) {
        for (i = 0u; i < PM_POWER_CHANNELS; ++i) {
            ps->overcurrent[i].latched = 0u;
            ps->overcurrent[i].value = PM_OC_DEFAULT_VALUE;
            ps->off_pending[i] = 0u;
        }
        return;
    }
    if (ch < PM_POWER_CHANNELS) {
        ps->overcurrent[ch].latched = 0u;
        ps->overcurrent[ch].value = PM_OC_DEFAULT_VALUE;
        ps->off_pending[ch] = 0u;
    }
}

rm_err_t pm_power_sample_retry_pending(pm_power_sample_t *ps)
{
    rm_err_t rc = RM_OK;
    unsigned ch;

    if (ps == NULL) {
        return RM_ERR_PARAM;
    }
    for (ch = 0u; ch < PM_POWER_CHANNELS; ++ch) {
        if (ps->off_pending[ch] != 0u) {
            rm_err_t one = pm_output_force_off(ps->out, ch);
            ps->off_pending[ch] = (one != RM_OK) ? 1u : 0u;
            if (one == RM_OK) {
                ps->off_changed = 1u;
            }
            if ((one != RM_OK) && (rc == RM_OK)) {
                rc = one;
            }
        }
    }
    return rc;
}

rm_err_t pm_power_calib_sample(pm_power_sample_t *ps, unsigned ch, float value)
{
    pm_cal_sample_t *cs;
    float ref;

    if ((ps == NULL) || (ch >= PM_POWER_CHANNELS)) {
        return RM_ERR_PARAM;
    }
    cs = &ps->cal_sample[ch];
    ref = ps->avg[ch * 2u].average;
    switch (cs->state) {
    case 0u:
        cs->sample1 = value;
        cs->ref1 = ref;
        cs->state = 1u;
        break;
    case 1u:
        cs->sample2 = value;
        cs->ref2 = ref;
        cs->state = 2u;
        break;
    case 2u:
        cs->sample1 = value;
        cs->ref1 = ref;
        cs->state = 3u;
        break;
    case 3u:
        cs->sample2 = value;
        cs->ref2 = ref;
        cs->state = 2u;
        break;
    default:
        cs->state = 0u;
        return RM_ERR_STATE;
    }
    return RM_OK;
}

rm_err_t pm_power_calib_calc(pm_power_sample_t *ps, unsigned ch)
{
    pm_cal_sample_t *cs;
    float d_sample;
    float d_ref;
    float scale;
    float bias;

    if ((ps == NULL) || (ch >= PM_POWER_CHANNELS)) {
        return RM_ERR_PARAM;
    }
    cs = &ps->cal_sample[ch];
    if (cs->state == 0u) {
        (void)pm_hal_log(ps->hal, "Calibration Fail: no sample!\r\n");
        return RM_ERR_STATE;
    }
    d_sample = cs->sample1 - cs->sample2;
    d_ref = cs->ref1 - cs->ref2;
    /* Reference calibration rejects spans below 50 ADC counts and 3 current
     * units before it computes a scale. */
    if (fabsf(d_ref) < 50.0f) {
        (void)pm_hal_log(ps->hal,
                         "ADC sample value spacing is less than minimum.\r\n");
        return RM_ERR_PARAM;
    }
    if (fabsf(d_sample) < 3.0f) {
        (void)pm_hal_log(ps->hal,
                         "Sample current spacing is less than minimum.\r\n");
        return RM_ERR_PARAM;
    }
    scale = d_sample / d_ref;
    bias = cs->sample2 - (scale * cs->ref2);
    if (scale > PM_CAL_SCALE_MAX) {
        (void)pm_hal_log(ps->hal, "Calibration Fail: scale > MAX\r\n");
        return RM_ERR_PARAM;
    }
    if (scale < PM_CAL_SCALE_MIN) {
        (void)pm_hal_log(ps->hal, "Calibration Fail: scale < MIN\r\n");
        return RM_ERR_PARAM;
    }
    if (bias > PM_CAL_BIAS_LIMIT) {
        (void)pm_hal_log(ps->hal, "Calibration Fail: bias > MAX\r\n");
        return RM_ERR_PARAM;
    }
    if (bias < -PM_CAL_BIAS_LIMIT) {
        (void)pm_hal_log(ps->hal, "Calibration Fail: bias < MIN\r\n");
        return RM_ERR_PARAM;
    }
    ps->cal[ch].current_scale = scale;
    ps->cal[ch].current_bias = bias;
    return RM_OK;
}
