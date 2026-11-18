#ifndef DSP_MEASURE_H
#define DSP_MEASURE_H

/*
 * Stage 6: Measure each channel.
 *
 * For one channel's dwell, measures the tag's phase (for ranging), its signal
 * size (for direction), and how trustworthy the reading is (SNR -> weight).
 *
 * The tag switches the received I/Q point back and forth along a straight
 * line. The direction of that line is the phase ranging needs. Steps:
 *
 *   1. Lock-in at the tone frequency f (from Stage 5), separately on I and on Q:
 *      multiply by a reference wave at f and average (Hann-weighted).
 *      This gives two complex numbers a (I) and b (Q).
 *   2. Phase of the line: a and b share the same timing part (when the tag
 *      started blinking, the analog filter's shift), so it cancels out of the
 *      angle of the (a, b) direction. That angle is only known modulo 180 deg.
 *   3. Pick the right 180 deg side using the blink's 1/3 duty: with the correct
 *      side, (2nd-harmonic) / (fundamental)^2 points in a known direction.
 *      With the wrong side it points the opposite way. (A 50% duty blink
 *      would make this impossible.)
 *   4. SNR: tone power vs. the same lock-in at 4 empty frequencies next to the
 *      tone (f +/- 3 and 4 frequency slots, where the Hann window makes the
 *      tone's own leakage exactly zero).
 *   5. Weight for ranging = SNR, set to 0 if the dwell is clipped / too short /
 *      too weak / the 180 deg choice isn't clear, and capped so one very strong
 *      channel can't outvote the rest.
 *
 * Pure C, no HAL. Uses a static window buffer: not reentrant.
 */

#include <stdbool.h>
#include <stdint.h>

#include "dsp_frontend.h"
#include "ranging.h"

/* Reasons a measurement got weight 0 (or is suspect). Bit flags. */
#define DSP_MEAS_F_TOO_SHORT    (1u << 0)
#define DSP_MEAS_F_CLIPPED      (1u << 1)
#define DSP_MEAS_F_LOW_SNR      (1u << 2)
#define DSP_MEAS_F_SIGN_UNSURE  (1u << 3)
#define DSP_MEAS_F_OVERFLOW     (1u << 4)

typedef struct {
    float duty;            /* tag on-fraction (CTRLF_PILOT_DUTY) */
    float hpf_hz;          /* analog high-pass corner (CTRLF_RX_HPF_HZ), 0 = none */
    float min_snr;         /* below this: weight 0 */
    float snr_cap;         /* weight never above this */
    float min_sign_margin; /* 180 deg decision must be at least this clear (0..1) */
    uint32_t min_samples;  /* shorter dwells are rejected */
} dsp_meas_cfg_t;

typedef struct {
    float    phase_rad;    /* direction of the tag's I/Q step, (-pi, pi] */
    float    amp_v;        /* size of the tag's I/Q step, volts at the ADC
                            * before the analog high-pass (corrected for it) */
    float    snr;          /* tone SNR, linear */
    float    harm_snr;     /* 2nd-harmonic SNR, linear */
    float    sign_margin;  /* how clear the 180 deg choice was: 1 = certain, 0 = coin flip */
    float    weight;       /* for ranging; 0 = don't use */
    uint32_t flags;        /* DSP_MEAS_F_* */
} dsp_meas_t;

void dsp_measure_default_cfg(dsp_meas_cfg_t *cfg);

/*
 * Measure one dwell at tone frequency tone_hz (from dsp_detect_tone).
 * Always fills *out. Returns true if out->weight > 0.
 */
bool dsp_measure(const dsp_meas_cfg_t *cfg, const dsp_dwell_t *dw, float tone_hz,
                 dsp_meas_t *out);

/* Package a measurement for ranging_estimate(). */
ranging_point_t dsp_meas_to_point(const dsp_meas_t *m, float rf_hz);

#endif /* DSP_MEASURE_H */
