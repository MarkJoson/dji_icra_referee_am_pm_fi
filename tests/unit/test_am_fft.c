#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "am/am_fft.h"
#include "test_am_common.h"

#define FFT_N 512u
#define FFT_BINS 32u

static int near_f(float actual, float expected, float eps)
{
    float diff = actual - expected;
    if (diff < 0.0f) {
        diff = -diff;
    }
    return diff <= eps;
}

/* Generate A*sin(2*pi*k*i/n) without libm, using a double recurrence. */
static void make_sine(float *out, size_t n, unsigned k, float amplitude)
{
    const double pi = 3.14159265358979323846;
    double theta = (2.0 * pi * (double)k) / (double)n;
    double half = theta / 2.0;
    double x2 = half * half;
    double ch = 0.0;
    double sh = 0.0;
    double term = 1.0;
    double c;
    double s;
    double y0 = 0.0;
    double y1;
    int m;
    size_t i;

    /* cos/sin(theta/2) by Taylor series, then double-angle formulas. */
    for (m = 0; m < 16; m += 2) {
        ch += (((m / 2) % 2) == 0) ? term : -term;
        term *= x2 / (double)((m + 1) * (m + 2));
    }
    term = half;
    for (m = 1; m < 16; m += 2) {
        sh += ((((m - 1) / 2) % 2) == 0) ? term : -term;
        term *= x2 / (double)((m + 1) * (m + 2));
    }
    c = (ch * ch) - (sh * sh);
    s = 2.0 * sh * ch;

    y1 = s;
    for (i = 0u; i < n; ++i) {
        double next = (2.0 * c * y1) - y0;
        out[i] = (float)((double)amplitude * y1);
        y0 = y1;
        y1 = next;
    }
}

static int test_fft_impulse(void)
{
    float samples[FFT_N];
    float bins[FFT_BINS];
    int fails = 0;
    size_t i;

    memset(samples, 0, sizeof(samples));
    samples[0] = 1.0f;
    memset(bins, 0, sizeof(bins));

    fails += am_test_check(am_fft_compute(samples, FFT_N, bins, FFT_BINS) ==
                               RM_OK,
                           "impulse compute ok");
    fails += am_test_check(near_f(bins[0], 0.0f, 1e-6f),
                           "impulse dc removed");
    for (i = 1u; i < FFT_BINS; ++i) {
        fails += am_test_check(near_f(bins[i], 1.0f / 512.0f, 1e-5f),
                               "impulse flat 1/n spectrum");
    }
    return fails;
}

static int test_fft_sine(void)
{
    float samples[FFT_N];
    float bins[FFT_BINS];
    int fails = 0;

    make_sine(samples, FFT_N, 16u, 100.0f);
    memset(bins, 0, sizeof(bins));
    fails += am_test_check(am_fft_compute(samples, FFT_N, bins, FFT_BINS) ==
                               RM_OK,
                           "sine compute ok");
    fails += am_test_check(near_f(bins[16], 50.0f, 0.05f),
                           "sine bin16 amplitude A/2");
    fails += am_test_check(bins[15] < 0.5f, "sine bin15 leakage");
    fails += am_test_check(bins[17] < 0.5f, "sine bin17 leakage");
    fails += am_test_check(bins[0] < 0.5f, "sine dc removed");
    return fails;
}

static int test_fft_small_size(void)
{
    float samples[64];
    float bins[16];
    int fails = 0;

    make_sine(samples, 64u, 8u, 20.0f);
    memset(bins, 0, sizeof(bins));
    fails += am_test_check(am_fft_compute(samples, 64u, bins, 16u) == RM_OK,
                           "n=64 compute ok");
    fails += am_test_check(near_f(bins[8], 10.0f, 0.01f),
                           "n=64 bin8 amplitude A/2");
    fails += am_test_check(bins[7] < 0.1f, "n=64 leakage");
    fails += am_test_check(bins[0] < 0.1f, "n=64 dc removed");
    return fails;
}

static int test_fft_rejects_bad_args(void)
{
    float samples[FFT_N];
    float bins[FFT_BINS];
    int fails = 0;

    memset(samples, 0, sizeof(samples));
    fails += am_test_check(am_fft_compute(NULL, FFT_N, bins, FFT_BINS) ==
                               RM_ERR_PARAM,
                           "fft rejects null samples");
    fails += am_test_check(am_fft_compute(samples, FFT_N, NULL, FFT_BINS) ==
                               RM_ERR_PARAM,
                           "fft rejects null bins");
    fails += am_test_check(am_fft_compute(samples, 500u, bins, FFT_BINS) ==
                               RM_ERR_PARAM,
                           "fft rejects non power of two");
    fails += am_test_check(am_fft_compute(samples, 1024u, bins, FFT_BINS) ==
                               RM_ERR_PARAM,
                           "fft rejects n > 512");
    fails += am_test_check(am_fft_compute(samples, FFT_N, bins, 0u) ==
                               RM_ERR_PARAM,
                           "fft rejects zero bins");
    fails += am_test_check(am_fft_compute(samples, FFT_N, bins, 257u) ==
                               RM_ERR_PARAM,
                           "fft rejects too many bins");
    return fails;
}

AM_TEST_CASE(test_fft_impulse);
AM_TEST_CASE(test_fft_sine);
AM_TEST_CASE(test_fft_small_size);
AM_TEST_CASE(test_fft_rejects_bad_args);
