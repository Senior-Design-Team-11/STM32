#include "sim_signal.h"
#include "ctrlf_params.h"

#include <math.h>

#define SIM_PI 3.14159265358979323846

static double wrap_pi(double a)
{
    a = fmod(a + SIM_PI, 2.0 * SIM_PI);
    if (a <= 0.0) {
        a += 2.0 * SIM_PI;
    }
    return a - SIM_PI;
}

void sim_rng_seed(sim_rng_t *r, uint32_t seed)
{
    r->s = seed ? seed : 0x9E3779B9u;   /* xorshift can't start at 0 */
}

static uint32_t rng_next(sim_rng_t *r)
{
    uint32_t x = r->s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    r->s = x;
    return x;
}

double sim_rng_uniform(sim_rng_t *r)
{
    return (double)(rng_next(r) >> 8) * (1.0 / 16777216.0);
}

double sim_rng_normal(sim_rng_t *r)
{
    /* Box-Muller. 1 - u keeps log() away from 0. */
    const double u1 = 1.0 - sim_rng_uniform(r);
    const double u2 = sim_rng_uniform(r);
    return sqrt(-2.0 * log(u1)) * cos(2.0 * SIM_PI * u2);
}

void sim_default_cfg(sim_cfg_t *c)
{
    c->fs_hz         = (double)CTRLF_ADC_RATE_HZ;
    c->n             = (uint32_t)((double)CTRLF_ADC_RATE_HZ * CTRLF_HOP_MEASURE_MS / 1000.0);
    c->rf_hz         = (double)CTRLF_CH0_HZ;

    c->range_m       = 3.0;
    c->sys_delay_s   = 50e-9;     /* PLACEHOLDER until bench calibration */
    c->tag_amp_v     = 5e-3;      /* PLACEHOLDER: depends on range and link budget */
    c->tag_phase_rad = 0.0;
    c->pilot_hz      = (double)CTRLF_PILOT_NOMINAL_HZ;
    c->duty          = (double)CTRLF_PILOT_DUTY;
    c->pilot_t0_s    = 0.0;

    c->leak_i_v      = 0.30;      /* PLACEHOLDER: TX->RX leakage at the ADC */
    c->leak_q_v      = -0.20;
    c->leak_prev_i_v = c->leak_i_v;   /* no channel-switch step by default */
    c->leak_prev_q_v = c->leak_q_v;

    c->iq_gain_err      = 0.0;
    c->iq_phase_err_rad = 0.0;
    c->hpf_hz        = 1.0 / (2.0 * SIM_PI * 1e3 * 100e-9);   /* 1 kOhm, 100 nF: ~1.59 kHz */
    c->noise_rms_v   = 0.5e-3;    /* PLACEHOLDER */
    c->adc_fs_v      = 2.5;       /* AD7380 differential, internal 2.5 V ref */
    c->seed          = 1u;
}

double sim_volts_per_lsb(const sim_cfg_t *c)
{
    return c->adc_fs_v / 32768.0;
}

double sim_round_trip_phase(double freq_hz, double range_m, double sys_delay_s,
                            double tag_phase_rad)
{
    const double tau = 2.0 * range_m / SIM_C_M_PER_S + sys_delay_s;
    /* fmod on f*tau first keeps precision: f*tau is ~1000 cycles */
    const double cycles = fmod(freq_hz * tau, 1.0);
    return wrap_pi(-2.0 * SIM_PI * cycles + tag_phase_rad);
}

double sim_tag_rf_phase(const sim_cfg_t *c)
{
    return sim_round_trip_phase(c->rf_hz, c->range_m, c->sys_delay_s, c->tag_phase_rad);
}

static int16_t quantize(double v, double v_per_lsb, uint32_t *clips)
{
    double code = floor(v / v_per_lsb + 0.5);
    if (code > 32767.0) {
        code = 32767.0;
        (*clips)++;
    } else if (code < -32768.0) {
        code = -32768.0;
        (*clips)++;
    }
    return (int16_t)code;
}

uint32_t sim_generate(const sim_cfg_t *c, int16_t *i_out, int16_t *q_out)
{
    sim_rng_t rng;
    sim_rng_seed(&rng, c->seed);

    const double th = sim_tag_rf_phase(c);
    const double tag_i = c->tag_amp_v * cos(th);
    const double tag_q = c->tag_amp_v * sin(th);

    /* First-order high-pass: y[n] = alpha * (y[n-1] + x[n] - x[n-1]).
     * Settled on the previous channel: input was the old leakage, output 0. */
    const double alpha = (c->hpf_hz > 0.0)
        ? 1.0 / (1.0 + 2.0 * SIM_PI * c->hpf_hz / c->fs_hz) : 1.0;
    double xi_prev = c->leak_prev_i_v, xq_prev = c->leak_prev_q_v;
    double yi = 0.0, yq = 0.0;

    const double gq = 1.0 + c->iq_gain_err;
    const double cs = cos(c->iq_phase_err_rad), sn = sin(c->iq_phase_err_rad);
    const double vpl = sim_volts_per_lsb(c);
    uint32_t clips = 0;

    for (uint32_t k = 0; k < c->n; k++) {
        const double t = (double)k / c->fs_hz;
        double ph = fmod((t - c->pilot_t0_s) * c->pilot_hz, 1.0);
        if (ph < 0.0) {
            ph += 1.0;
        }
        const double on = (ph < c->duty) ? 1.0 : 0.0;

        /* ideal baseband */
        const double bi = c->leak_i_v + on * tag_i;
        const double bq = c->leak_q_v + on * tag_q;

        /* demodulator imbalance: Q = g * (Q cos e - I sin e) */
        const double xi = bi;
        const double xq = gq * (bq * cs - bi * sn);

        if (c->hpf_hz > 0.0) {
            yi = alpha * (yi + xi - xi_prev);
            yq = alpha * (yq + xq - xq_prev);
        } else {
            yi = xi;
            yq = xq;
        }
        xi_prev = xi;
        xq_prev = xq;

        const double vi = yi + c->noise_rms_v * sim_rng_normal(&rng);
        const double vq = yq + c->noise_rms_v * sim_rng_normal(&rng);
        i_out[k] = quantize(vi, vpl, &clips);
        q_out[k] = quantize(vq, vpl, &clips);
    }
    return clips;
}

double sim_channel_hz(uint32_t ch)
{
    return (double)CTRLF_CH0_HZ + (double)ch * (double)CTRLF_CH_SPACING_HZ;
}

void sim_sweep_init(sim_sweep_t *sw, const sim_cfg_t *base, uint32_t seed)
{
    sw->base = *base;
    sw->base.n = (uint32_t)(base->fs_hz * CTRLF_HOP_DWELL_MS / 1000.0);
    sim_rng_seed(&sw->rng, seed);
    sw->leak_min_v = 0.15;
    sw->leak_max_v = 0.40;
    sw->leak_i = base->leak_i_v;
    sw->leak_q = base->leak_q_v;
}

void sim_sweep_channel(sim_sweep_t *sw, uint32_t ch, sim_cfg_t *out)
{
    *out = sw->base;
    out->rf_hz = sim_channel_hz(ch);

    /* leakage changes from channel to channel: new size and angle */
    const double mag = sw->leak_min_v + (sw->leak_max_v - sw->leak_min_v) * sim_rng_uniform(&sw->rng);
    const double ang = 2.0 * SIM_PI * sim_rng_uniform(&sw->rng);
    out->leak_prev_i_v = sw->leak_i;
    out->leak_prev_q_v = sw->leak_q;
    out->leak_i_v = mag * cos(ang);
    out->leak_q_v = mag * sin(ang);
    sw->leak_i = out->leak_i_v;
    sw->leak_q = out->leak_q_v;

    /* the tag keeps blinking across hops: timing looks random per dwell */
    out->pilot_t0_s = sim_rng_uniform(&sw->rng) / out->pilot_hz;
    out->seed = (uint32_t)(sim_rng_uniform(&sw->rng) * 4294967295.0) | 1u;
}

void sim_interleave(const int16_t *i, const int16_t *q, uint32_t n, int16_t *iq)
{
    for (uint32_t k = 0; k < n; k++) {
        iq[2u * k] = i[k];
        iq[2u * k + 1u] = q[k];
    }
}
