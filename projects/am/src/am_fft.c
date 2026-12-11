#include "am/am_fft.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/*
 * Twiddle factors for a 512-point transform:
 *   g_tw_re[k] = cos(2*pi*k/512)
 *   g_tw_im[k] = sin(2*pi*k/512),  k = 0 .. 255
 *
 * The table is built once at run time from a double-precision rotation
 * recurrence (no libm, no absolute addresses).  An n-point transform
 * (n <= 512, power of two) uses the same table with a stride of 512/n,
 * because W_n^j == W_512^(j * 512/n).  This replaces the original
 * firmware's rodata table at 0x080114A0.
 */
static float g_tw_re[AM_FFT_MAX_SIZE / 2u];
static float g_tw_im[AM_FFT_MAX_SIZE / 2u];
static bool g_tw_ready;

/* File-scope scratch: AM FFT is single-context by contract. */
static float g_fft_re[AM_FFT_MAX_SIZE];
static float g_fft_im[AM_FFT_MAX_SIZE];

static void am_fft_twiddle_init(void)
{
    /* cos/sin(2*pi/512) in double precision. */
    const double c1 = 0.99992470183914453722;
    const double s1 = 0.01227153828571992539;
    double c = 1.0;
    double s = 0.0;
    size_t k;

    if (g_tw_ready) {
        return;
    }
    for (k = 0u; k < (AM_FFT_MAX_SIZE / 2u); ++k) {
        double nc;
        g_tw_re[k] = (float)c;
        g_tw_im[k] = (float)s;
        nc = (c * c1) - (s * s1);
        s = (s * c1) + (c * s1);
        c = nc;
    }
    g_tw_ready = true;
}

/* sqrtf() without libm (the host test link does not include -lm). */
static float am_fft_sqrt(float x)
{
    uint32_t u;
    float r;
    unsigned i;

    if (!(x > 0.0f)) {
        return 0.0f;
    }
    memcpy(&u, &x, sizeof(u));
    u = (u >> 1u) + 0x1fc00000u;
    memcpy(&r, &u, sizeof(r));
    for (i = 0u; i < 6u; ++i) {
        r = 0.5f * (r + (x / r));
    }
    return r;
}

rm_err_t am_fft_compute(const float *samples, size_t n, float *bins,
                        size_t bin_count)
{
    size_t i;
    size_t j;
    size_t len;
    size_t half;
    size_t stride;
    float mean = 0.0f;

    if ((samples == NULL) || (bins == NULL)) {
        return RM_ERR_PARAM;
    }
    if ((n < 2u) || (n > AM_FFT_MAX_SIZE) || ((n & (n - 1u)) != 0u)) {
        return RM_ERR_PARAM;
    }
    if ((bin_count == 0u) || (bin_count > (n / 2u))) {
        return RM_ERR_PARAM;
    }

    am_fft_twiddle_init();

    for (i = 0u; i < n; ++i) {
        mean += samples[i];
    }
    mean /= (float)n;

    for (i = 0u; i < n; ++i) {
        g_fft_re[i] = samples[i] - mean;
        g_fft_im[i] = 0.0f;
    }

    /* Bit-reversal permutation. */
    j = 0u;
    for (i = 1u; i < n; ++i) {
        size_t bit = n >> 1u;
        while ((j & bit) != 0u) {
            j ^= bit;
            bit >>= 1u;
        }
        j ^= bit;
        if (i < j) {
            float tr = g_fft_re[i];
            float ti = g_fft_im[i];
            g_fft_re[i] = g_fft_re[j];
            g_fft_im[i] = g_fft_im[j];
            g_fft_re[j] = tr;
            g_fft_im[j] = ti;
        }
    }

    /* Iterative radix-2 butterflies (forward: exp(-i 2*pi*k/n)). */
    for (len = 2u; len <= n; len <<= 1u) {
        half = len >> 1u;
        stride = AM_FFT_MAX_SIZE / len;
        for (i = 0u; i < n; i += len) {
            for (j = 0u; j < half; ++j) {
                size_t tw = j * stride;
                float wr = g_tw_re[tw];
                float wi = -g_tw_im[tw];
                size_t a = i + j;
                size_t b = a + half;
                float tr = (wr * g_fft_re[b]) - (wi * g_fft_im[b]);
                float ti = (wr * g_fft_im[b]) + (wi * g_fft_re[b]);

                g_fft_re[b] = g_fft_re[a] - tr;
                g_fft_im[b] = g_fft_im[a] - ti;
                g_fft_re[a] += tr;
                g_fft_im[a] += ti;
            }
        }
    }

    for (i = 0u; i < bin_count; ++i) {
        float re = g_fft_re[i];
        float im = g_fft_im[i];
        bins[i] = am_fft_sqrt((re * re) + (im * im)) / (float)n;
    }
    return RM_OK;
}
