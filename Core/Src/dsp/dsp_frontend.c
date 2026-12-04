/*
 * Stage 4: Clean and shrink. See dsp_frontend.h.
 */
#include "dsp_frontend.h"

#include <math.h>
#include <stddef.h>

static float s_taps[DSP_FE_NUM_TAPS];

/*
 * Windowed-sinc low-pass: an ideal low-pass shape (sinc) cut to NUM_TAPS
 * and smoothed with a Blackman window so it stops well outside the passband
 * (~-74 dB). Symmetric taps -> linear phase: same small delay at every
 * frequency, and the same on I and Q, so it doesn't change the tag's phase.
 */
// works out the 32 filter taps for the given sample rate
static void design_lowpass(float fs_hz)
{
    const float fc = DSP_FE_CUTOFF_HZ / fs_hz;           /* cycles per sample */
    const float mid = 0.5f * (float)(DSP_FE_NUM_TAPS - 1u);
    float sum = 0.0f;
    for (uint32_t k = 0; k < DSP_FE_NUM_TAPS; k++) {
        const float t = (float)k - mid;
        const float sinc = (t == 0.0f) ? 2.0f * fc
                                        : sinf(2.0f * PI * fc * t) / (PI * t);
        const float x = 2.0f * PI * (float)k / (float)(DSP_FE_NUM_TAPS - 1u);
        const float win = 0.42f - 0.5f * cosf(x) + 0.08f * cosf(2.0f * x);
        s_taps[k] = sinc * win;
        sum += s_taps[k];
    }
    for (uint32_t k = 0; k < DSP_FE_NUM_TAPS; k++) {
        s_taps[k] /= sum;                                /* DC gain = 1 */
    }
}

// hands back the filter taps (the tests use this)
const float *dsp_fe_taps(void)
{
    return s_taps;
}

// sets up the front end designs the filter works out volts per adc count and how many samples to skip after a hop
void dsp_fe_init(dsp_fe_t *fe, float fs_in_hz)
{
    design_lowpass(fs_in_hz);
    fe->fs_in_hz = fs_in_hz;
    fe->volts_per_lsb = CTRLF_ADC_FS_V / 32768.0f;
    fe->settle_in = (uint32_t)(fs_in_hz * (float)CTRLF_HOP_SETTLE_MS / 1000.0f);
    dsp_fe_reset(fe);
}

// call after every channel hop clears the filter memory so the last channel doesnt leak in and restarts the settle count
void dsp_fe_reset(dsp_fe_t *fe)
{
    /* Re-init clears the filter's memory, so the old channel can't leak in. */
    arm_fir_decimate_init_f32(&fe->fir_i, DSP_FE_NUM_TAPS, DSP_FE_DECIM,
                              s_taps, fe->state_i, DSP_FE_MAX_BLOCK);
    arm_fir_decimate_init_f32(&fe->fir_q, DSP_FE_NUM_TAPS, DSP_FE_DECIM,
                              s_taps, fe->state_q, DSP_FE_MAX_BLOCK);
    fe->since_reset = 0;
}

// same as reset but for when you already waited for things to settle so only the filter warmup gets skipped (locate uses this)
void dsp_fe_reset_settled(dsp_fe_t *fe)
{
    dsp_fe_reset(fe);
    /* pretend the settle time already passed, except for the filter warm-up */
    fe->since_reset = (fe->settle_in > DSP_FE_NUM_TAPS) ? fe->settle_in - DSP_FE_NUM_TAPS : 0u;
}

// empties the dwell buffer before filling it for a new channel
void dsp_dwell_clear(dsp_dwell_t *dw, float fs_hz)
{
    dw->n = 0;
    dw->fs_hz = fs_hz;
    dw->clipped = 0;
    dw->overflow = 0;
}

// the main stage 4 step takes raw adc samples converts to volts counts clipping filters and keeps every 4th one
// drops samples from the settle time and puts the clean ones in the dwell buffer for stages 5 and 6
dsp_fe_status_t dsp_fe_process(dsp_fe_t *fe, const int16_t *iq, uint32_t n,
                               bool blank, dsp_dwell_t *dw)
{
    if (fe == NULL || iq == NULL || dw == NULL || (n % DSP_FE_DECIM) != 0u) {
        return DSP_FE_BAD_ARGS;
    }

    while (n > 0u) {
        const uint32_t m = (n < DSP_FE_MAX_BLOCK) ? n : DSP_FE_MAX_BLOCK;

        /* codes -> volts, and count clipping on samples we'll keep */
        for (uint32_t k = 0; k < m; k++) {
            const int16_t ci = iq[2u * k], cq = iq[2u * k + 1u];
            fe->in_i[k] = (float)ci * fe->volts_per_lsb;
            fe->in_q[k] = (float)cq * fe->volts_per_lsb;
            if (!blank && fe->since_reset + k >= fe->settle_in &&
                (ci >= CTRLF_DSP_CLIP_CODE || ci <= -CTRLF_DSP_CLIP_CODE ||
                 cq >= CTRLF_DSP_CLIP_CODE || cq <= -CTRLF_DSP_CLIP_CODE)) {
                dw->clipped++;
            }
        }

        /* filter + decimate (always, so the filter memory stays continuous) */
        arm_fir_decimate_f32(&fe->fir_i, fe->in_i, fe->out_i, m);
        arm_fir_decimate_f32(&fe->fir_q, fe->in_q, fe->out_q, m);

        /* keep outputs whose newest input sample is past the settle time */
        if (!blank) {
            for (uint32_t j = 0; j < m / DSP_FE_DECIM; j++) {
                const uint32_t newest_in = fe->since_reset + j * DSP_FE_DECIM + (DSP_FE_DECIM - 1u);
                if (newest_in < fe->settle_in) {
                    continue;
                }
                if (dw->n >= DSP_DWELL_MAX) {
                    dw->overflow++;
                    continue;
                }
                dw->i[dw->n] = fe->out_i[j];
                dw->q[dw->n] = fe->out_q[j];
                dw->n++;
            }
        }

        fe->since_reset += m;
        iq += 2u * m;
        n -= m;
    }
    return DSP_FE_OK;
}
