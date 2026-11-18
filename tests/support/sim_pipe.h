#ifndef SIM_PIPE_H
#define SIM_PIPE_H

/*
 * Glue for tests: simulate one channel's dwell and push it through Stage 4
 * the way the firmware will (dsp_fe_reset on the hop, then DMA-sized blocks).
 */

#include "dsp_frontend.h"
#include "sim_signal.h"

#define SIM_PIPE_MAX_SAMPLES  20000u
#define SIM_PIPE_BLOCK        512u     /* pairs per "DMA half-buffer" */

/* Generate c->n samples (rounded down to a multiple of DSP_FE_DECIM), reset fe,
 * clear dw, run Stage 4. Returns the simulator's clip count. */
uint32_t sim_pipe_dwell(const sim_cfg_t *c, dsp_fe_t *fe, dsp_dwell_t *dw);

/* Raw interleaved samples from the last sim_pipe_dwell() call. */
const int16_t *sim_pipe_last_iq(uint32_t *n_pairs);

#endif /* SIM_PIPE_H */
