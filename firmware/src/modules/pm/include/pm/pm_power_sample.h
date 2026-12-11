#ifndef PM_POWER_SAMPLE_H
#define PM_POWER_SAMPLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pm/pm_hal.h"
#include "pm/pm_output.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PM_ADC_CHANNELS 9u
#define PM_POWER_CHANNELS 3u
#define PM_VOLTAGE_ADC_CHANNELS 6u
#define PM_AVG_WINDOW 10u

/* Per-channel 0x20-byte calibration block (power_par* / ch* EF key). */
typedef struct pm_power_calib {
    float current_scale;       /* +0x00 */
    float current_bias;        /* +0x04 */
    float voltage_scale;       /* +0x08 */
    float voltage_bias;        /* +0x0C */
    float big_current_scale;   /* +0x10 */
    float big_current_bias;    /* +0x14 */
    float overload_threshold;  /* +0x18 */
    float default_threshold;   /* +0x1C */
} pm_power_calib_t;

/* 0x20-byte moving-average state, one per averaged ADC channel. */
typedef struct pm_power_avg {
    uint16_t samples[PM_AVG_WINDOW]; /* +0x00 */
    uint32_t sum;                    /* +0x14 */
    uint32_t index;                  /* +0x18 */
    float average;                   /* +0x1C */
} pm_power_avg_t;

/* 0x0C-byte calibration override block (0x200039e4 in the reference). */
typedef struct pm_cal_override {
    uint8_t flag;      /* +0x00 */
    uint8_t pad[3];    /* +0x01 */
    float current;     /* +0x04, used by AUTOTEST */
    float voltage;     /* +0x08, used by AUTOTEST and the fast-current path */
} pm_cal_override_t;

/* 0x10-byte instantaneous over-current block (0x20003af0 in the reference).
 * The reference initialises value=0.0, bias=15.0, threshold=1e8; corrected =
 * value + (I^3 - bias^3), so the default path accumulates from zero and can
 * latch once the cubic term exceeds the threshold. */
typedef struct pm_overcurrent {
    float value;     /* +0x00 corrected current / cubic base */
    float bias;      /* +0x04 cubic bias */
    float threshold; /* +0x08 latch threshold */
    uint8_t latched; /* +0x0C */
    uint8_t pad[3];
} pm_overcurrent_t;

/* 0x14-byte two-point calibration sample block (0x20003b1c). */
typedef struct pm_cal_sample {
    float sample1; /* +0x00 */
    float ref1;    /* +0x04 */
    float sample2; /* +0x08 */
    float ref2;    /* +0x0C */
    uint8_t state; /* +0x10 */
    uint8_t pad[3];
} pm_cal_sample_t;

typedef struct pm_power_sample {
    pm_power_calib_t cal[PM_POWER_CHANNELS];
    pm_cal_sample_t cal_sample[PM_POWER_CHANNELS];
    pm_cal_override_t override[PM_POWER_CHANNELS];
    pm_overcurrent_t overcurrent[PM_POWER_CHANNELS];
    pm_power_avg_t avg[PM_VOLTAGE_ADC_CHANNELS];
    uint16_t raw[PM_ADC_CHANNELS];
    float values[PM_ADC_CHANNELS]; /* {Iavg0,V0,Ifast0,...} per channel */
    uint8_t off_pending[PM_POWER_CHANNELS];
    uint8_t off_changed;
    uint32_t frame_count;
    const pm_hal_t *hal;
    pm_output_t *out;
} pm_power_sample_t;

RM_STATIC_ASSERT(sizeof(pm_power_calib_t) == 0x20u, "calib block must be 0x20 bytes");
RM_STATIC_ASSERT(sizeof(pm_power_avg_t) == 0x20u, "avg block must be 0x20 bytes");
RM_STATIC_ASSERT(sizeof(pm_cal_override_t) == 0x0Cu, "override block must be 0x0C bytes");
RM_STATIC_ASSERT(sizeof(pm_overcurrent_t) == 0x10u, "overcurrent block must be 0x10 bytes");
RM_STATIC_ASSERT(sizeof(pm_cal_sample_t) == 0x14u, "cal sample block must be 0x14 bytes");

void pm_power_calib_defaults(pm_power_calib_t *cal);
void pm_power_sample_init(pm_power_sample_t *ps, const pm_hal_t *hal,
                          pm_output_t *out);
void pm_power_sample_bind_output(pm_power_sample_t *ps, pm_output_t *out);

/* Feed one 9-channel ADC scan.  Channels 0..5 are averaged (voltage and
 * averaged current); channels 6..8 are the fast current path.  Returns the
 * first GPIO shutdown error while still servicing every protected channel. */
rm_err_t pm_power_sample_update(pm_power_sample_t *ps,
                                const uint16_t adc[PM_ADC_CHANNELS], size_t count);

const float *pm_power_sample_values(const pm_power_sample_t *ps);
const uint16_t *pm_power_sample_raw(const pm_power_sample_t *ps);

rm_err_t pm_power_sample_set_calib(pm_power_sample_t *ps, unsigned ch,
                                   const pm_power_calib_t *cal);
rm_err_t pm_power_sample_set_overcurrent(pm_power_sample_t *ps, unsigned ch,
                                         float value, float bias, float threshold);
rm_err_t pm_power_sample_set_override(pm_power_sample_t *ps, unsigned ch,
                                      bool enable, float current, float voltage);
bool pm_power_sample_is_latched(const pm_power_sample_t *ps, unsigned ch);
void pm_power_sample_clear_latch(pm_power_sample_t *ps, unsigned ch);
/* Retry fast-path shutdown writes that failed on an earlier ADC frame. */
rm_err_t pm_power_sample_retry_pending(pm_power_sample_t *ps);

/* Two-point current calibration, matching 08024fe0 / 08024bac. */
rm_err_t pm_power_calib_sample(pm_power_sample_t *ps, unsigned ch, float value);
rm_err_t pm_power_calib_calc(pm_power_sample_t *ps, unsigned ch);

#ifdef __cplusplus
}
#endif

#endif /* PM_POWER_SAMPLE_H */
