/*
 * End to end: raw simulated ADC samples for a 50-channel sweep
 *   -> Stage 4 (clean/shrink) -> Stage 5 (find tone) -> Stage 6 (measure)
 *   -> Stage 7 (range) -> distance.
 *
 * Channels are visited in shuffled hop order. Every channel has its own
 * leakage (and the hop spike from the previous one), random blink timing,
 * and noise.
 */
#include "dsp_detect.h"
#include "dsp_measure.h"
#include "ranging.h"
#include "sim_pipe.h"
#include "unit.h"

#define SYS_DELAY 50e-9

static dsp_fe_t fe;
static dsp_dwell_t dw;

typedef struct {
    bool   tone_found;
    float  tone_hz;
    uint32_t weighted;            /* channels with weight > 0 */
    ranging_result_t r;
} sweep_out_t;

static void hop_order(uint32_t *order, uint32_t seed)
{
    sim_rng_t rng;
    sim_rng_seed(&rng, seed);
    for (uint32_t k = 0; k < CTRLF_NUM_CHANNELS; k++) order[k] = k;
    for (uint32_t k = CTRLF_NUM_CHANNELS - 1u; k > 0; k--) {
        const uint32_t j = (uint32_t)(sim_rng_uniform(&rng) * (k + 1u));
        const uint32_t t = order[k]; order[k] = order[j]; order[j] = t;
    }
}

/* Run the whole chain on one simulated sweep. */
static void run_sweep(const sim_cfg_t *base, uint32_t seed, sweep_out_t *o)
{
    dsp_detect_cfg_t dcfg;
    dsp_meas_cfg_t mcfg;
    ranging_cfg_t rcfg;
    dsp_detect_default_cfg(&dcfg);
    dsp_measure_default_cfg(&mcfg);
    ranging_default_cfg(&rcfg);
    rcfg.cal_delay_s = (float)SYS_DELAY;

    sim_sweep_t sw;
    sim_sweep_init(&sw, base, seed);
    uint32_t order[CTRLF_NUM_CHANNELS];
    hop_order(order, seed + 7u);

    dsp_fe_init(&fe, (float)base->fs_hz);
    ranging_point_t pts[CTRLF_NUM_CHANNELS];
    *o = (sweep_out_t){0};

    for (uint32_t h = 0; h < CTRLF_NUM_CHANNELS; h++) {
        sim_cfg_t c;
        sim_sweep_channel(&sw, order[h], &c);
        sim_pipe_dwell(&c, &fe, &dw);                  /* Stage 4 */

        if (!o->tone_found) {                          /* Stage 5, until found */
            dsp_tone_t t;
            if (dsp_detect_tone(&dcfg, &dw, &t)) {
                o->tone_found = true;
                o->tone_hz = t.freq_hz;
            }
        }
        dsp_meas_t m = {0};                            /* Stage 6 */
        if (o->tone_found) {
            dsp_measure(&mcfg, &dw, o->tone_hz, &m);
        }
        if (m.weight > 0.0f) o->weighted++;
        pts[h] = dsp_meas_to_point(&m, (float)c.rf_hz);
    }
    ranging_estimate(&rcfg, pts, CTRLF_NUM_CHANNELS, &o->r);   /* Stage 7 */
}

static void test_clean_sweeps(void)
{
    const double ranges[] = {0.8, 3.0, 6.5, 12.0};
    for (unsigned i = 0; i < 4; i++) {
        sim_cfg_t c;
        sim_default_cfg(&c);
        c.range_m = ranges[i];
        c.sys_delay_s = SYS_DELAY;
        c.tag_phase_rad = 0.7 * i;
        sweep_out_t o;
        run_sweep(&c, 100u + i, &o);
        CHECK(o.tone_found);
        CHECK_EQ_INT(o.weighted, CTRLF_NUM_CHANNELS);
        CHECK(o.r.valid);
        CHECK_NEAR(o.r.range_m, ranges[i], 0.03);
    }
}

/* Tag clock 3.5% slow, noisy receiver: still finds and ranges the tag. */
static void test_noisy_offset_clock(void)
{
    sim_cfg_t c;
    sim_default_cfg(&c);
    c.range_m = 4.0;
    c.sys_delay_s = SYS_DELAY;
    c.pilot_hz = CTRLF_PILOT_NOMINAL_HZ * 0.965;
    c.noise_rms_v = 10e-3;                 /* 2x the tag step, per raw sample */
    sweep_out_t o;
    run_sweep(&c, 200u, &o);
    CHECK(o.tone_found);
    CHECK_NEAR(o.tone_hz, c.pilot_hz, 15.0);
    CHECK(o.r.valid);
    CHECK_NEAR(o.r.range_m, 4.0, 4.0 * o.r.range_std_m + 0.05);
    CHECK(o.r.range_std_m < 0.3f);
}

/* Repeat noisy sweeps: errors match the reported uncertainty. */
static void test_reported_uncertainty_end_to_end(void)
{
    double sum_z2 = 0;
    int valid = 0;
    const int trials = 20;
    for (int t = 0; t < trials; t++) {
        sim_cfg_t c;
        sim_default_cfg(&c);
        c.range_m = 5.0;
        c.sys_delay_s = SYS_DELAY;
        c.noise_rms_v = 15e-3;
        sweep_out_t o;
        run_sweep(&c, 300u + (uint32_t)t, &o);
        if (!o.r.valid) continue;
        valid++;
        const double z = (o.r.range_m - 5.0) / o.r.range_std_m;
        sum_z2 += z * z;
    }
    CHECK(valid >= trials - 1);
    CHECK(sum_z2 / valid < 2.5);           /* honest to within a factor ~1.6 in std */
}

/* No tag: Stage 5 never finds a tone, ranging gets nothing usable. */
static void test_no_tag(void)
{
    sim_cfg_t c;
    sim_default_cfg(&c);
    c.tag_amp_v = 0.0;
    c.noise_rms_v = 2e-3;
    sweep_out_t o;
    run_sweep(&c, 400u, &o);
    CHECK(!o.tone_found);
    CHECK(!o.r.valid);
}

int main(void)
{
    RUN(test_clean_sweeps);
    RUN(test_noisy_offset_clock);
    RUN(test_reported_uncertainty_end_to_end);
    RUN(test_no_tag);
    return UNIT_SUMMARY();
}
