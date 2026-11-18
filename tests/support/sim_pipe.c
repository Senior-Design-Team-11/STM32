#include "sim_pipe.h"

static int16_t s_i[SIM_PIPE_MAX_SAMPLES], s_q[SIM_PIPE_MAX_SAMPLES];
static int16_t s_iq[2u * SIM_PIPE_MAX_SAMPLES];
static uint32_t s_n;

uint32_t sim_pipe_dwell(const sim_cfg_t *c, dsp_fe_t *fe, dsp_dwell_t *dw)
{
    sim_cfg_t cc = *c;
    if (cc.n > SIM_PIPE_MAX_SAMPLES) cc.n = SIM_PIPE_MAX_SAMPLES;
    cc.n -= cc.n % DSP_FE_DECIM;
    const uint32_t clips = sim_generate(&cc, s_i, s_q);
    sim_interleave(s_i, s_q, cc.n, s_iq);
    s_n = cc.n;

    dsp_fe_reset(fe);
    dsp_dwell_clear(dw, (float)(cc.fs_hz / DSP_FE_DECIM));
    for (uint32_t k = 0; k < cc.n; k += SIM_PIPE_BLOCK) {
        const uint32_t m = (cc.n - k < SIM_PIPE_BLOCK) ? cc.n - k : SIM_PIPE_BLOCK;
        dsp_fe_process(fe, &s_iq[2u * k], m, false, dw);
    }
    return clips;
}

const int16_t *sim_pipe_last_iq(uint32_t *n_pairs)
{
    *n_pairs = s_n;
    return s_iq;
}
