#ifndef DSP_FRONTEND_H
#define DSP_FRONTEND_H

/*
 * Stage 4: Clean and shrink.
 *
 * Takes raw AD7380 sample blocks (as the DMA delivers them) and turns them into
 * a short, clean I/Q stream for one channel's dwell:
 *
 *   1. Throw away samples we must not use:
 *        - the first CTRLF_HOP_SETTLE_MS after a channel switch (PLL settling and
 *          the analog high-pass "hop spike"), counted from dsp_fe_reset()
 *        - whole blocks the caller marks blank (e.g. while sending a command)
 *   2. Count clipped samples (|code| >= CTRLF_DSP_CLIP_CODE) among the kept ones.
 *      A clipped dwell is flagged so Stage 6 gives it weight 0.
 *   3. Convert codes to volts.
 *   4. Low-pass filter + keep every CTRLF_DECIM_FACTOR-th sample (500 -> 125 kS/s).
 *      The board has no analog anti-alias filter, so this FIR is the only thing
 *      stopping high-frequency noise from folding into the tag's band.
 *   5. Append the result to the dwell buffer that Stages 5 and 6 read.
 *
 * DC (leakage) removal is done per dwell in Stages 5 and 6 (subtract the dwell's
 * mean), not here, because the mean is only known once the dwell is complete.
 *
 * Pure C + CMSIS-DSP, no HAL. Not reentrant: one dsp_fe_t per receive stream.
 */

#include <stdbool.h>
#include <stdint.h>

#include "dsp_math.h"
#include "ctrlf_params.h"

#define DSP_FE_DECIM       CTRLF_DECIM_FACTOR
#define DSP_FE_NUM_TAPS    32u      /* FIR length (anti-alias low-pass) */
#define DSP_FE_CUTOFF_HZ   25000.0f /* passes the tag tone + harmonics, stops aliasing bands */
#define DSP_FE_MAX_BLOCK   1024u    /* largest block handled in one pass (I/Q pairs) */

/* Decimated samples kept for one dwell. 9 ms at 125 kS/s = 1125, with margin. */
#define DSP_DWELL_MAX      2048u

/* One channel's clean samples, filled by Stage 4, read by Stages 5 and 6. */
typedef struct {
    float    i[DSP_DWELL_MAX];
    float    q[DSP_DWELL_MAX];
    uint32_t n;            /* samples in i[] / q[] */
    float    fs_hz;        /* their sample rate (after decimation) */
    uint32_t clipped;      /* kept input samples that were clipped */
    uint32_t overflow;     /* output samples dropped because the buffer was full */
} dsp_dwell_t;

typedef struct {
    arm_fir_decimate_instance_f32 fir_i, fir_q;
    float    state_i[DSP_FE_NUM_TAPS + DSP_FE_MAX_BLOCK - 1u];
    float    state_q[DSP_FE_NUM_TAPS + DSP_FE_MAX_BLOCK - 1u];
    float    in_i[DSP_FE_MAX_BLOCK], in_q[DSP_FE_MAX_BLOCK];
    float    out_i[DSP_FE_MAX_BLOCK / DSP_FE_DECIM], out_q[DSP_FE_MAX_BLOCK / DSP_FE_DECIM];
    uint32_t settle_in;     /* input samples to drop after each reset */
    uint32_t since_reset;   /* input samples seen since the last reset */
    float    fs_in_hz;
    float    volts_per_lsb;
} dsp_fe_t;

typedef enum {
    DSP_FE_OK = 0,
    DSP_FE_BAD_ARGS,       /* NULL pointer, or n not a multiple of DSP_FE_DECIM */
} dsp_fe_status_t;

/* Design the filter and reset. fs_in_hz is the ADC rate (CTRLF_ADC_RATE_HZ). */
void dsp_fe_init(dsp_fe_t *fe, float fs_in_hz);

/* Call on every channel switch: clears filter memory, restarts the settle timer. */
void dsp_fe_reset(dsp_fe_t *fe);

/* Same, for data that starts after the PLL already settled (CAPTURE_REC_SETTLED):
 * only the filter's warm-up (DSP_FE_NUM_TAPS input samples) is dropped. */
void dsp_fe_reset_settled(dsp_fe_t *fe);

/* Empty a dwell buffer before a new channel. */
void dsp_dwell_clear(dsp_dwell_t *dw, float fs_hz);

/*
 * Process one block of interleaved raw samples (I0, Q0, I1, Q1, ...), n pairs.
 * n must be a multiple of DSP_FE_DECIM; any length is fine otherwise.
 * blank = true: keep the filter running but don't output this block.
 */
dsp_fe_status_t dsp_fe_process(dsp_fe_t *fe, const int16_t *iq, uint32_t n,
                               bool blank, dsp_dwell_t *dw);

/* Exposed for tests: the low-pass taps (DC gain 1). */
const float *dsp_fe_taps(void);

#endif /* DSP_FRONTEND_H */
