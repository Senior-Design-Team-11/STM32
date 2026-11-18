/*
 * Stage 6 (dsp/dsp_measure.c): per-channel phase, 180 deg choice, amplitude, SNR, weight.
 */
#include "dsp_detect.h"
#include "dsp_measure.h"
#include "sim_pipe.h"
#include "unit.h"

static dsp_fe_t fe;
static dsp_dwell_t dw;

static double wrap(double a)
{
    while (a > M_PI) a -= 2 * M_PI;
    while (a <= -M_PI) a += 2 * M_PI;
    return a;
}

static void run(sim_cfg_t *c, float tone_hz, dsp_meas_t *m)
{
    dsp_meas_cfg_t cfg;
    dsp_measure_default_cfg(&cfg);
    c->n = (uint32_t)(c->fs_hz * CTRLF_HOP_DWELL_MS / 1000.0);
    dsp_fe_init(&fe, (float)c->fs_hz);
    sim_pipe_dwell(c, &fe, &dw);
    dsp_measure(&cfg, &dw, tone_hz, m);
}

/*
 * The big one: the full phase (not just modulo 180 deg) comes out right for
 * many distances and random blink timings. This is what ranging needs.
 */
static void test_phase_correct_incl_180(void)
{
    sim_rng_t rng;
    sim_rng_seed(&rng, 11u);
    int wrong_side = 0;
    for (int t = 0; t < 100; t++) {
        sim_cfg_t c;
        sim_default_cfg(&c);
        c.range_m = 0.5 + 10.0 * sim_rng_uniform(&rng);
        c.tag_phase_rad = 2 * M_PI * sim_rng_uniform(&rng);
        c.pilot_t0_s = sim_rng_uniform(&rng) / c.pilot_hz;
        c.seed = (uint32_t)t + 1u;
        dsp_meas_t m;
        run(&c, (float)c.pilot_hz, &m);
        const double err = wrap(m.phase_rad - sim_tag_rf_phase(&c));
        if (fabs(err) > M_PI / 2) wrong_side++;
        /* noise-limited: allow 5x the scatter this SNR predicts, plus a
         * small floor for ADC rounding */
        else CHECK_NEAR(err, 0.0, 5.0 / (2.0 * sqrt(m.snr)) + 0.003);
        CHECK(m.sign_margin > 0.8f);
        CHECK(m.weight > 0.0f);
    }
    CHECK_EQ_INT(wrong_side, 0);
}

/* The tone frequency comes from Stage 5, with its small error. Still correct. */
static void test_with_detected_frequency(void)
{
    dsp_detect_cfg_t dcfg;
    dsp_detect_default_cfg(&dcfg);
    const double offs[] = {-0.04, 0.0, 0.03};
    for (unsigned i = 0; i < 3; i++) {
        sim_cfg_t c;
        sim_default_cfg(&c);
        c.pilot_hz = CTRLF_PILOT_NOMINAL_HZ * (1.0 + offs[i]);
        c.pilot_t0_s = 2.3e-4;
        c.range_m = 2.0 + i;
        c.n = (uint32_t)(c.fs_hz * CTRLF_HOP_DWELL_MS / 1000.0);
        dsp_fe_init(&fe, (float)c.fs_hz);
        sim_pipe_dwell(&c, &fe, &dw);
        dsp_tone_t tone;
        CHECK(dsp_detect_tone(&dcfg, &dw, &tone));
        dsp_meas_cfg_t mcfg;
        dsp_measure_default_cfg(&mcfg);
        dsp_meas_t m;
        dsp_measure(&mcfg, &dw, tone.freq_hz, &m);
        CHECK_NEAR(wrap(m.phase_rad - sim_tag_rf_phase(&c)), 0.0, 0.02);
    }
}

/* The analog filter's exact corner is uncertain ("HP provisional"): if the
 * real board had no filter at all, the 180 deg choice must still be right. */
static void test_robust_to_filter_mismatch(void)
{
    const double corners[] = {0.0, 800.0, 3000.0};
    for (unsigned i = 0; i < 3; i++) {
        sim_cfg_t c;
        sim_default_cfg(&c);
        c.hpf_hz = corners[i];
        c.leak_i_v = c.leak_q_v = 0.0;    /* no filter -> keep DC small */
        c.leak_prev_i_v = c.leak_prev_q_v = 0.0;
        c.pilot_t0_s = 1e-4 * (i + 1);
        dsp_meas_t m;
        run(&c, (float)c.pilot_hz, &m);
        CHECK_NEAR(wrap(m.phase_rad - sim_tag_rf_phase(&c)), 0.0, 0.02);
        CHECK(m.sign_margin > 0.5f);
    }
}

/* Stage 5's frequency can be tens of Hz off at low SNR. The phase doesn't
 * care: a frequency error turns the I and Q results by the same amount, and
 * only the angle between them is used. */
static void test_tolerates_frequency_error(void)
{
    const double errs[] = {-50.0, -20.0, 20.0, 50.0};
    for (unsigned i = 0; i < 4; i++) {
        sim_cfg_t c;
        sim_default_cfg(&c);
        c.range_m = 1.0 + i;
        c.pilot_t0_s = 1.1e-4 * (i + 1);
        dsp_meas_t m;
        run(&c, (float)(c.pilot_hz + errs[i]), &m);
        CHECK_NEAR(wrap(m.phase_rad - sim_tag_rf_phase(&c)), 0.0, 0.03);
        CHECK(m.weight > 0.0f);
    }
}

/* Amplitude comes out as the tag's step size, corrected for the filter. */
static void test_amplitude(void)
{
    const double amps[] = {1e-3, 5e-3, 20e-3};
    for (unsigned i = 0; i < 3; i++) {
        sim_cfg_t c;
        sim_default_cfg(&c);
        c.tag_amp_v = amps[i];
        c.noise_rms_v = 0.1e-3;
        dsp_meas_t m;
        run(&c, (float)c.pilot_hz, &m);
        CHECK_NEAR(m.amp_v / amps[i], 1.0, 0.05);
    }
}

/*
 * SNR is honest: over many noisy runs, the phase scatter matches what the
 * reported SNR predicts (std = 1 / (2 sqrt(SNR)) for this SNR definition).
 * This is what makes weight = SNR the right weight for ranging.
 */
static void test_snr_predicts_phase_noise(void)
{
    const double noises[] = {5e-3, 15e-3};
    for (unsigned i = 0; i < 2; i++) {
        double sum_e2 = 0, sum_inv = 0;
        const int trials = 300;
        for (int t = 0; t < trials; t++) {
            sim_cfg_t c;
            sim_default_cfg(&c);
            c.noise_rms_v = noises[i];
            c.seed = 1000u * (i + 1) + (uint32_t)t;
            c.pilot_t0_s = 1e-5 * t;
            dsp_meas_t m;
            run(&c, (float)c.pilot_hz, &m);
            const double e = wrap(m.phase_rad - sim_tag_rf_phase(&c));
            sum_e2 += e * e;
            sum_inv += 1.0 / (4.0 * m.snr);
        }
        const double measured_var = sum_e2 / trials;
        const double predicted_var = sum_inv / trials;
        CHECK_NEAR(measured_var / predicted_var, 1.0, 0.3);
    }
}

static void test_weight_rules(void)
{
    sim_cfg_t c;
    dsp_meas_t m;

    sim_default_cfg(&c);                  /* strong: capped */
    c.noise_rms_v = 0.01e-3;
    run(&c, (float)c.pilot_hz, &m);
    CHECK_NEAR(m.weight, CTRLF_DSP_MEAS_SNR_CAP, 1e-3);

    sim_default_cfg(&c);                  /* far too weak: weight 0 */
    c.noise_rms_v = 200e-3;
    run(&c, (float)c.pilot_hz, &m);
    CHECK(m.weight == 0.0f);
    CHECK(m.flags & DSP_MEAS_F_LOW_SNR);

    sim_default_cfg(&c);                  /* clipped: weight 0 */
    c.leak_i_v = c.leak_prev_i_v = 2.6;   /* leakage beyond full scale, no filter */
    c.hpf_hz = 0.0;
    run(&c, (float)c.pilot_hz, &m);
    CHECK(m.flags & DSP_MEAS_F_CLIPPED);
    CHECK(m.weight == 0.0f);

    dsp_meas_cfg_t cfg;                   /* too short */
    dsp_measure_default_cfg(&cfg);
    dw.n = 10u;
    CHECK(!dsp_measure(&cfg, &dw, 2133.0f, &m));
    CHECK(m.flags & DSP_MEAS_F_TOO_SHORT);
}

/* Packaging for ranging. */
static void test_to_point(void)
{
    dsp_meas_t m = {0};
    m.phase_rad = 1.25f;
    m.weight = 42.0f;
    const ranging_point_t p = dsp_meas_to_point(&m, 915e6f);
    CHECK_NEAR(p.freq_hz, 915e6, 100);
    CHECK_NEAR(p.phase_rad, 1.25, 1e-6);
    CHECK_NEAR(p.weight, 42.0, 1e-6);
}

int main(void)
{
    RUN(test_phase_correct_incl_180);
    RUN(test_with_detected_frequency);
    RUN(test_robust_to_filter_mismatch);
    RUN(test_tolerates_frequency_error);
    RUN(test_amplitude);
    RUN(test_snr_predicts_phase_noise);
    RUN(test_weight_rules);
    RUN(test_to_point);
    return UNIT_SUMMARY();
}
