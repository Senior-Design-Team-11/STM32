#ifndef RANGING_H
#define RANGING_H

/*
 * Stage 7: Range. Turns one sweep of per-channel tag measurements into a distance.
 *
 * Idea: the tag's signal travels scanner -> tag -> scanner, a total delay tau.
 * On a channel at frequency f, that delay shows up as a phase of -2*pi*f*tau.
 * Step through ~50 channels and the phase falls on a straight line vs
 * frequency. The slope of that line gives tau, and tau gives the distance:
 *
 *     slope = -2*pi*tau        range = c * (tau - cal_delay) / 2
 *
 * cal_delay is the part of tau that is inside the scanner (cables, SAW filter,
 * amplifiers). It has to be measured on the bench with a tag at a known distance.
 *
 * How the fit works (and why it isn't "unwrap, then RANSAC"):
 *   1. Coarse search: try every delay in [tau_min, tau_max] and keep the one whose
 *      line best matches all the phases at once. This works on the wrapped
 *      (-pi..pi) phases directly, so nothing has to be unwrapped first, and a
 *      skipped channel or a bad reading can't throw off everything after it.
 *   2. "Unwrap" each phase to whichever copy (+/- 2*pi) is closest to that line.
 *   3. Weighted least-squares line fit. Drop readings that sit far from the
 *      line (outliers, e.g. a channel where Stage 6 picked the wrong 180 deg
 *      side), refit, and repeat until the set of kept readings stops changing.
 *   4. Check that the result can be trusted: enough readings kept (as a count
 *      and as a fraction), small leftover error, and a small uncertainty on
 *      the distance.
 *
 * Pure C, no HAL: runs on the STM32 and in the laptop tests.
 *
 * Sign convention: phase = -2*pi*f*tau + const. If the real receiver's Q
 * output turns out flipped, bench calibration will show this (the distance
 * goes down when the tag moves away). Fix it by negating phase in Stage 6.
 */

#include <stdbool.h>
#include <stdint.h>

/* Largest sweep ranging_estimate() accepts. CTRLF_NUM_CHANNELS is 50. */
#define RANGING_MAX_POINTS  64u

/* One channel's measurement from Stage 6. */
typedef struct {
    float freq_hz;    /* channel frequency */
    float phase_rad;  /* tag phase on that channel, any 2*pi wrap is fine */
    float weight;     /* how much to trust it; use linear SNR. <= 0 means skip */
} ranging_point_t;

typedef struct {
    float tau_min_s;          /* coarse search window for the total delay */
    float tau_max_s;
    float tau_step_s;         /* coarse search step */
    float cal_delay_s;        /* delay inside the scanner (bench calibration) */
    float outlier_rad;        /* drop readings farther than this from the line */
    uint32_t min_points;      /* need at least this many kept readings */
    float min_keep_frac;      /* and at least this fraction of the usable ones.
                               * Random phases (no tag) keep ~25%, so this is
                               * what rejects pure noise. */
    float max_resid_rms_rad;  /* typical leftover error must be below this */
    float max_range_std_m;    /* distance uncertainty must be below this */
} ranging_cfg_t;

typedef enum {
    RANGING_OK = 0,
    RANGING_BAD_INPUT,       /* NULL pointer, n > RANGING_MAX_POINTS, bad cfg */
    RANGING_TOO_FEW_POINTS,  /* not enough usable or kept readings */
    RANGING_POOR_FIT,        /* readings don't line up (no tag, noise, motion):
                              * too few kept, or too much leftover error */
    RANGING_UNCERTAIN,       /* line fits, but distance uncertainty is too big */
} ranging_status_t;

typedef struct {
    ranging_status_t status;
    bool valid;            /* status == RANGING_OK: safe to show/use the range */
    float range_m;         /* filled in even if not valid, for debugging */
    float range_std_m;     /* 1-sigma uncertainty of range_m */
    float delay_s;         /* total measured delay tau */
    float resid_rms_rad;   /* weighted RMS distance of kept readings from the line */
    uint32_t n_used;       /* readings kept in the final fit */
    uint32_t n_input;      /* readings with weight > 0 */
} ranging_result_t;

/* Defaults from ctrlf_params.h plus placeholders (cal_delay_s = 0 until measured). */
void ranging_default_cfg(ranging_cfg_t *cfg);

/*
 * Estimate the range from one sweep. Readings can be in any order (hop order
 * is fine). pts is sorted by frequency in place. Always fills *out.
 * The caller decides separately whether the scanner moved too much during the sweep.
 */
ranging_status_t ranging_estimate(const ranging_cfg_t *cfg,
                                  ranging_point_t *pts, uint32_t n,
                                  ranging_result_t *out);

#endif /* RANGING_H */
