#ifndef AM_FFT_H
#define AM_FFT_H

#include <stddef.h>

#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * AM vibration spectrum front end.
 *
 * am_fft_compute() performs a forward, radix-2, decimation-in-time complex
 * FFT on n real samples (n power of two, n <= 512) with the sample mean
 * removed first (per-channel bias/DC removal).  The magnitude of the first
 * bin_count positive-frequency bins is written to bins[]:
 *
 *     bins[k] = sqrt(re[k]^2 + im[k]^2) / n,   k = 0 .. bin_count-1
 *
 * Ordering: bins[k] is frequency k * fs / n, i.e. bins[0] is DC (forced to
 * zero by the mean removal) and bins[n/2] would be Nyquist.  Because the
 * transform is an n-point complex FFT of a real signal, negative-frequency
 * bins are not mirrored into bins[]; callers that need the full one-sided
 * spectrum use bin_count = n/2.
 *
 * Scaling: the 1/n factor makes a pure sine of amplitude A at an exact bin
 * k (0 < k < n/2) produce bins[k] == A/2.  The original AM firmware used a
 * 256-point complex FFT plus a real-FFT recombination and scaled bin 0 by
 * 1/512 and bins 1.. by 1/256; only the ordering (first 32 positive-frequency
 * bins) and ratios between channels are preserved here.  All AM decision
 * thresholds are ratio-based or operate on the time-domain samples, so this
 * constant-factor difference does not change detection behaviour.  See the
 * module report for the open differential-test item.
 *
 * The implementation uses file-scope scratch (2 x 512 floats) and is
 * therefore not reentrant: call it from one task/ISR context at a time.
 */

#define AM_FFT_MAX_SIZE 512u
#define AM_FFT_BIN_COUNT 32u

rm_err_t am_fft_compute(const float *samples, size_t n, float *bins,
                        size_t bin_count);

#ifdef __cplusplus
}
#endif

#endif /* AM_FFT_H */
