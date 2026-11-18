#ifndef DSP_DETECT_H
#define DSP_DETECT_H

/*
 * Stage 5 (tone part): find the tag's ranging tone and decide if a tag is there.
 *
 * The tag's clock is an RC oscillator (no crystal), so its tone is somewhere
 * near 2.13 kHz but not exactly. This finds the real frequency:
 *
 *   1. Remove the dwell's mean (leftover DC/leakage), apply a Hann window
 *      (stops the strong DC end of the spectrum from leaking into the search band).
 *   2. One complex FFT of I + jQ (zero-padded to DSP_DETECT_FFT_LEN).
 *      Power at +f and -f is added: the tag moves the I/Q point back and
 *      forth along a line, which puts equal energy at +f and -f.
 *   3. Strongest bin inside [f_min, f_max] (nominal +/- tag clock tolerance),
 *      then interpolate between bins for a finer frequency estimate.
 *   4. Noise level = median power over a nearby band, skipping the tone and
 *      its harmonics. Median, not mean, so the tone can't inflate it.
 *   5. Tag present if: tone SNR >= min_snr, AND the 2nd harmonic is there too
 *      (a 1/3-duty blink always has one; a stray interfering sine wave doesn't).
 *
 * The ID-reply decode (the other half of Stage 5) waits on the reply format.
 * Pure C + CMSIS-DSP, no HAL. Uses static work buffers: not reentrant.
 */

#include <stdbool.h>
#include <stdint.h>

#include "dsp_frontend.h"

#define DSP_DETECT_FFT_LEN  2048u

typedef struct {
    float f_min_hz, f_max_hz;   /* where to look for the tone */
    float min_snr;              /* tone SNR needed to call it "present" (linear) */
    float harm_min_frac;        /* 2nd-harmonic SNR must be >= this * tone SNR */
    float noise_lo_hz, noise_hi_hz;   /* band used to estimate the noise level */
} dsp_detect_cfg_t;

typedef struct {
    bool  present;
    float freq_hz;     /* refined tone frequency (valid even if !present) */
    float snr;         /* tone power / noise power - 1, linear */
    float harm_snr;    /* same, at 2 * freq_hz */
    float noise_pow;   /* noise power per FFT bin (for debugging) */
} dsp_tone_t;

/* Search band from CTRLF_PILOT_SEARCH_MIN/MAX_HZ, thresholds from ctrlf_params.h. */
void dsp_detect_default_cfg(dsp_detect_cfg_t *cfg);

/*
 * Look for the tone in one dwell. Uses the first DSP_DETECT_FFT_LEN samples
 * if there are more. Returns out->present. Needs at least 256 samples.
 */
bool dsp_detect_tone(const dsp_detect_cfg_t *cfg, const dsp_dwell_t *dw, dsp_tone_t *out);

#endif /* DSP_DETECT_H */
