#ifndef SIM_SIGNAL_H
#define SIM_SIGNAL_H

/*
 * Fake receiver: makes the raw I/Q samples the AD7380 would hand the STM32
 * during one channel's dwell, with a tag blinking in front of the scanner.
 * Test-only code (tests/support/), never built into the firmware.
 *
 * Built from the hardware spec in CTRL-F/PROJECT_REFERENCE.md section 8a,
 * not from the old DSP playground. What it models, in signal order:
 *
 *   1. Leakage: the scanner hearing its own transmitter plus still reflections.
 *      Coherent receiver, so this is a constant (DC) I/Q value per channel.
 *   2. Tag: switches its antenna between two states with a 1/3-duty square
 *      wave at ~2.13 kHz. While "on" it adds a fixed I/Q vector whose angle
 *      is the round-trip phase -2*pi*f*(2R/c + sys_delay) + tag_phase.
 *      The blink starts at a random time (pilot_t0_s), and its frequency is
 *      off by the tag's RC-clock error (pilot_hz).
 *   3. I/Q imbalance in the demodulator (optional, default off).
 *   4. The 1.6 kHz first-order analog high-pass, same on I and Q. It starts
 *      settled on the previous channel's leakage, so a channel switch shows
 *      up as a decaying step (~0.1 ms).
 *   5. White noise, then 16-bit quantization at +/-2.5 V with clipping.
 *
 * Not modeled yet: the downlink command dips, ADC timing jitter, phase noise,
 * multipath, other tags.
 */

#include <stdint.h>

#define SIM_C_M_PER_S  299792458.0

typedef struct {
    double   fs_hz;            /* ADC sample rate per channel */
    uint32_t n;                /* samples to make */
    double   rf_hz;            /* channel frequency */

    double   range_m;          /* scanner-to-tag distance */
    double   sys_delay_s;      /* delay inside the scanner (what ranging calibrates out) */
    double   tag_amp_v;        /* size of the I/Q jump when the tag switches */
    double   tag_phase_rad;    /* fixed extra phase from the tag's reflection */
    double   pilot_hz;         /* actual blink frequency (nominal * (1 + clock error)) */
    double   duty;             /* fraction of each period the tag is "on" */
    double   pilot_t0_s;       /* time of a rising edge (sets the blink's timing) */

    double   leak_i_v, leak_q_v;            /* leakage on this channel */
    double   leak_prev_i_v, leak_prev_q_v;  /* leakage on the previous channel */

    double   iq_gain_err;      /* Q gain = 1 + this */
    double   iq_phase_err_rad; /* Q axis skew */
    double   hpf_hz;           /* analog high-pass corner, 0 = none */
    double   noise_rms_v;      /* per channel, at the ADC */
    double   adc_fs_v;         /* +/- full scale */
    uint32_t seed;             /* same seed -> same noise */
} sim_cfg_t;

/* Values matching the real board and ctrlf_params.h. One measurement dwell
 * at channel 0, tag at 3 m, no channel-switch step, a little noise. */
void sim_default_cfg(sim_cfg_t *cfg);

/* Fill i_out/q_out (cfg->n samples each) with raw ADC codes.
 * Returns how many samples clipped. */
uint32_t sim_generate(const sim_cfg_t *cfg, int16_t *i_out, int16_t *q_out);

/* The answer the DSP should get: the angle of the tag's I/Q jump, before
 * the analog filter and imbalance. Wrapped to (-pi, pi]. */
double sim_tag_rf_phase(const sim_cfg_t *cfg);

/* Ideal ranging phase for a tag at range_m on channel freq_hz, wrapped.
 * Same formula sim_generate uses; shared so the tests agree with it. */
double sim_round_trip_phase(double freq_hz, double range_m, double sys_delay_s,
                            double tag_phase_rad);

/* Volts per ADC code (adc_fs_v / 32768). */
double sim_volts_per_lsb(const sim_cfg_t *cfg);

/* Small deterministic random source for tests. */
typedef struct { uint32_t s; } sim_rng_t;

/*
 * Full sweep: one config per channel, as if the scanner hopped through them.
 * Each channel gets its own frequency, a new random leakage (and the hop spike
 * from the previous channel's leakage), random blink timing and its own noise.
 * The dwell length covers settle + measure time (CTRLF_HOP_DWELL_MS).
 */
typedef struct {
    sim_cfg_t base;
    sim_rng_t rng;
    double    leak_i, leak_q;   /* leakage on the previous channel */
    double    leak_min_v, leak_max_v;
} sim_sweep_t;

void sim_sweep_init(sim_sweep_t *sw, const sim_cfg_t *base, uint32_t seed);
/* Config for channel index ch (0 .. CTRLF_NUM_CHANNELS-1), visited next. */
void sim_sweep_channel(sim_sweep_t *sw, uint32_t ch, sim_cfg_t *out);
/* Channel index -> frequency (CTRLF_CH0_HZ + ch * CTRLF_CH_SPACING_HZ). */
double sim_channel_hz(uint32_t ch);

/* Separate I/Q arrays -> interleaved I0,Q0,I1,Q1,... (what the DMA delivers). */
void sim_interleave(const int16_t *i, const int16_t *q, uint32_t n, int16_t *iq);

void   sim_rng_seed(sim_rng_t *r, uint32_t seed);
double sim_rng_uniform(sim_rng_t *r);   /* [0, 1) */
double sim_rng_normal(sim_rng_t *r);    /* mean 0, std 1 */

#endif /* SIM_SIGNAL_H */
