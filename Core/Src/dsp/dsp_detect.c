/*
 * Stage 5 (tone part). See dsp_detect.h.
 */
#include "dsp_detect.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define N_FFT        DSP_DETECT_FFT_LEN
#define MIN_SAMPLES  256u
#define MAX_NOISE_BINS 512u

/* Power in FFT bin k, |X(k)|^2 + |X(-k)|^2, is a sum of two noise terms, so for
 * pure noise it follows a Gamma(2) distribution whose mean is 1.192 * median. */
#define GAMMA2_MEAN_PER_MEDIAN  1.1916f

static float s_buf[2u * N_FFT];          /* interleaved re, im */
static float s_pow[N_FFT / 2u];          /* two-sided power, bins 0 .. N/2-1 */
static float s_noise[MAX_NOISE_BINS];

// default settings search band around 2.13khz plus the snr thresholds from ctrlf_params.h
void dsp_detect_default_cfg(dsp_detect_cfg_t *cfg)
{
    cfg->f_min_hz      = CTRLF_PILOT_SEARCH_MIN_HZ;
    cfg->f_max_hz      = CTRLF_PILOT_SEARCH_MAX_HZ;
    cfg->min_snr       = CTRLF_DSP_DETECT_MIN_SNR;
    cfg->harm_min_frac = CTRLF_DSP_HARM_MIN_FRAC;
    cfg->noise_lo_hz   = 1000.0f;   /* above most of the analog high-pass roll-off */
    cfg->noise_hi_hz   = 10000.0f;
}

// sorts the list and returns the middle value used for the noise level so the tone cant drag it up
static float median_inplace(float *v, uint32_t n)
{
    /* insertion sort: n is a few hundred at most, once per dwell */
    for (uint32_t i = 1; i < n; i++) {
        const float key = v[i];
        uint32_t j = i;
        while (j > 0u && v[j - 1u] > key) {
            v[j] = v[j - 1u];
            j--;
        }
        v[j] = key;
    }
    return (n & 1u) ? v[n / 2u] : 0.5f * (v[n / 2u - 1u] + v[n / 2u]);
}

// checks if a freq is close to the tone or any of its first 5 harmonics so we skip those when measuring noise
static bool near_harmonic(float f, float f0, float width)
{
    for (int h = 1; h <= 5; h++) {
        if (fabsf(f - (float)h * f0) < width) {
            return true;
        }
    }
    return false;
}

// the main stage 5 step fft the dwell find the strongest peak near 2.13khz and work out its exact freq
// says tag present only if the snr is high enough and the 2nd harmonic is there too
bool dsp_detect_tone(const dsp_detect_cfg_t *cfg, const dsp_dwell_t *dw, dsp_tone_t *out)
{
    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof *out);
    if (cfg == NULL || dw == NULL || dw->n < MIN_SAMPLES || dw->fs_hz <= 0.0f) {
        return false;
    }

    const uint32_t n = (dw->n < N_FFT) ? dw->n : N_FFT;
    const float fs = dw->fs_hz;
    const float bin_hz = fs / (float)N_FFT;

    /* 1. mean removal + periodic Hann window, zero-padded */
    float mi = 0.0f, mq = 0.0f;
    for (uint32_t k = 0; k < n; k++) {
        mi += dw->i[k];
        mq += dw->q[k];
    }
    mi /= (float)n;
    mq /= (float)n;
    for (uint32_t k = 0; k < N_FFT; k++) {
        if (k < n) {
            const float w = 0.5f - 0.5f * cosf(2.0f * PI * (float)k / (float)n);
            s_buf[2u * k]      = w * (dw->i[k] - mi);
            s_buf[2u * k + 1u] = w * (dw->q[k] - mq);
        } else {
            s_buf[2u * k] = 0.0f;
            s_buf[2u * k + 1u] = 0.0f;
        }
    }

    /* 2. FFT, then add +f and -f power */
    arm_cfft_f32(&arm_cfft_sR_f32_len2048, s_buf, 0, 1);
    s_pow[0] = 0.0f;
    for (uint32_t k = 1; k < N_FFT / 2u; k++) {
        const float *p = &s_buf[2u * k];
        const float *m = &s_buf[2u * (N_FFT - k)];
        s_pow[k] = p[0] * p[0] + p[1] * p[1] + m[0] * m[0] + m[1] * m[1];
    }

    /* 3. peak in the search band, then Gaussian interpolation between bins
     *    (fit a parabola to log power: accurate for a Hann-windowed peak) */
    /* include the bins that straddle the band edges: a tone right at the
     * edge has its peak in the bin just outside */
    uint32_t k_lo = (uint32_t)floorf(cfg->f_min_hz / bin_hz);
    uint32_t k_hi = (uint32_t)ceilf(cfg->f_max_hz / bin_hz);
    if (k_lo < 2u) k_lo = 2u;
    if (k_hi > N_FFT / 4u) k_hi = N_FFT / 4u;   /* keep 2f inside the spectrum */
    if (k_hi < k_lo) {
        return false;
    }
    uint32_t k0 = k_lo;
    for (uint32_t k = k_lo + 1u; k <= k_hi; k++) {
        if (s_pow[k] > s_pow[k0]) k0 = k;
    }
    float delta = 0.0f;
    {
        const float a = logf(s_pow[k0 - 1u] + 1e-30f);
        const float b = logf(s_pow[k0] + 1e-30f);
        const float c = logf(s_pow[k0 + 1u] + 1e-30f);
        const float den = a - 2.0f * b + c;
        if (den < 0.0f) {
            delta = 0.5f * (a - c) / den;
            if (delta > 0.5f) delta = 0.5f;
            if (delta < -0.5f) delta = -0.5f;
        }
    }
    out->freq_hz = ((float)k0 + delta) * bin_hz;

    /* 4. noise: median over the noise band, away from DC and the harmonics.
     *    Hann main lobe is +/- 2 original bins (2 * fs / n); skip a bit more. */
    const float skip_hz = 3.0f * fs / (float)n;
    uint32_t nn = 0;
    for (uint32_t k = 1; k < N_FFT / 2u && nn < MAX_NOISE_BINS; k++) {
        const float f = (float)k * bin_hz;
        if (f < cfg->noise_lo_hz || f > cfg->noise_hi_hz) continue;
        if (near_harmonic(f, out->freq_hz, skip_hz)) continue;
        s_noise[nn++] = s_pow[k];
    }
    if (nn < 16u) {
        return false;
    }
    const float noise = median_inplace(s_noise, nn) * GAMMA2_MEAN_PER_MEDIAN;
    out->noise_pow = noise;
    if (!(noise > 0.0f)) {
        return false;
    }

    /* 5. tone and 2nd-harmonic SNR, then the decision */
    out->snr = s_pow[k0] / noise - 1.0f;
    const uint32_t k2 = (uint32_t)lroundf(2.0f * out->freq_hz / bin_hz);
    float p2 = 0.0f;
    for (uint32_t k = k2 - 1u; k <= k2 + 1u; k++) {
        if (s_pow[k] > p2) p2 = s_pow[k];
    }
    out->harm_snr = p2 / noise - 1.0f;

    out->present = out->snr >= cfg->min_snr &&
                   out->harm_snr >= cfg->harm_min_frac * out->snr;
    return out->present;
}
