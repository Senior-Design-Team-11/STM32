/*
 * Stage 7 (loc/ranging.c): distance from phase vs. frequency across a sweep.
 *
 * Each test builds a sweep the way Stage 6 would hand it over: one
 * {frequency, phase, weight} per channel, in hop (shuffled) order, with the
 * phase wrapped to (-pi, pi]. Phases come from sim_round_trip_phase(), the
 * same formula the fake receiver uses.
 */
#include "ranging.h"
#include "ctrlf_params.h"
#include "sim_signal.h"
#include "unit.h"

#define NCH       CTRLF_NUM_CHANNELS
#define SYS_DELAY 50e-9       /* "inside the scanner" delay used by these tests */
#define TAG_PHASE 1.1         /* arbitrary fixed tag reflection phase */

static ranging_point_t pts[RANGING_MAX_POINTS];

static double ch_freq(uint32_t k)
{
    return (double)CTRLF_CH0_HZ + (double)k * (double)CTRLF_CH_SPACING_HZ;
}

/* Fill pts with a sweep in shuffled hop order. Returns NCH. */
static uint32_t make_sweep(double range_m, double phase_noise_rad, uint32_t seed)
{
    sim_rng_t rng;
    sim_rng_seed(&rng, seed);
    for (uint32_t k = 0; k < NCH; k++) {
        double ph = sim_round_trip_phase(ch_freq(k), range_m, SYS_DELAY, TAG_PHASE);
        ph += phase_noise_rad * sim_rng_normal(&rng);
        ph = atan2(sin(ph), cos(ph));
        pts[k] = (ranging_point_t){(float)ch_freq(k), (float)ph, 1.0f};
    }
    for (uint32_t k = NCH - 1u; k > 0; k--) {     /* shuffle: hop order */
        const uint32_t j = (uint32_t)(sim_rng_uniform(&rng) * (k + 1u));
        const ranging_point_t t = pts[k];
        pts[k] = pts[j];
        pts[j] = t;
    }
    return NCH;
}

static ranging_cfg_t cfg(void)
{
    ranging_cfg_t c;
    ranging_default_cfg(&c);
    c.cal_delay_s = (float)SYS_DELAY;
    return c;
}

static void test_exact_phases(void)
{
    const double ranges[] = {0.3, 1.0, 3.0, 5.0, 10.0, 15.0, 25.0};
    for (unsigned i = 0; i < sizeof ranges / sizeof ranges[0]; i++) {
        ranging_cfg_t c = cfg();
        ranging_result_t r;
        const uint32_t n = make_sweep(ranges[i], 0.0, 10u + i);
        CHECK_EQ_INT(ranging_estimate(&c, pts, n, &r), RANGING_OK);
        CHECK(r.valid);
        CHECK_NEAR(r.range_m, ranges[i], 0.005);
        CHECK_EQ_INT(r.n_used, NCH);
        CHECK(r.resid_rms_rad < 0.01f);
    }
}

/* Noisy phases: the error should be about the size of the reported std. */
static void test_noise_matches_reported_std(void)
{
    ranging_cfg_t c = cfg();
    double sum_z2 = 0;
    const int trials = 200;
    for (int t = 0; t < trials; t++) {
        ranging_result_t r;
        make_sweep(4.0, 0.1, 100u + (uint32_t)t);    /* ~6 deg phase noise */
        ranging_estimate(&c, pts, NCH, &r);
        CHECK(r.valid);
        CHECK(r.range_std_m > 0.02f && r.range_std_m < 0.12f);
        const double z = (r.range_m - 4.0) / r.range_std_m;
        sum_z2 += z * z;
    }
    /* if the std is honest, the average z^2 is ~1 */
    CHECK_NEAR(sum_z2 / trials, 1.0, 0.35);
}

/* Bad channels (random phase): dropped, answer unaffected. */
static void test_random_outliers_dropped(void)
{
    ranging_cfg_t c = cfg();
    ranging_result_t r;
    make_sweep(7.0, 0.05, 7u);
    sim_rng_t rng;
    sim_rng_seed(&rng, 99u);
    for (int k = 0; k < 8; k++) {
        pts[k * 5].phase_rad = (float)(M_PI * (2.0 * sim_rng_uniform(&rng) - 1.0));
    }
    CHECK_EQ_INT(ranging_estimate(&c, pts, NCH, &r), RANGING_OK);
    CHECK_NEAR(r.range_m, 7.0, 0.1);
    CHECK(r.n_used >= NCH - 8u && r.n_used < NCH);
}

/* Stage 6 got the 180 deg side wrong on some channels: those get dropped. */
static void test_flipped_channels_dropped(void)
{
    ranging_cfg_t c = cfg();
    ranging_result_t r;
    make_sweep(2.5, 0.02, 8u);
    for (int k = 0; k < 6; k++) {
        pts[k * 7].phase_rad += (float)M_PI;
    }
    CHECK_EQ_INT(ranging_estimate(&c, pts, NCH, &r), RANGING_OK);
    CHECK_NEAR(r.range_m, 2.5, 0.05);
    CHECK_EQ_INT(r.n_used, NCH - 6u);
}

/* Skipped channels (gaps in frequency) don't confuse the fit. */
static void test_missing_channels(void)
{
    ranging_cfg_t c = cfg();
    ranging_result_t r;
    make_sweep(12.0, 0.03, 9u);
    /* keep only 15 of the 50, spread unevenly: skip by giving them weight 0 */
    for (uint32_t k = 15; k < NCH; k++) {
        pts[k].weight = 0.0f;
    }
    CHECK_EQ_INT(ranging_estimate(&c, pts, NCH, &r), RANGING_OK);
    CHECK_EQ_INT(r.n_input, 15);
    CHECK_NEAR(r.range_m, 12.0, 0.2);
}

/* Weak channels (low weight, more noise) count less. */
static void test_weights_used(void)
{
    ranging_cfg_t c = cfg();
    sim_rng_t rng;
    sim_rng_seed(&rng, 5u);
    double err_w = 0, err_flat = 0;
    for (int t = 0; t < 50; t++) {
        make_sweep(6.0, 0.0, 300u + (uint32_t)t);
        for (uint32_t k = 0; k < NCH; k++) {
            const bool weak = (k % 2u) == 0u;
            const double sd = weak ? 0.35 : 0.05;
            pts[k].phase_rad += (float)(sd * sim_rng_normal(&rng));
            pts[k].weight = (float)(1.0 / (sd * sd));   /* = SNR scale */
        }
        ranging_point_t copy[NCH];
        for (uint32_t k = 0; k < NCH; k++) copy[k] = pts[k];

        ranging_result_t r;
        ranging_estimate(&c, pts, NCH, &r);
        err_w += fabs(r.range_m - 6.0);

        for (uint32_t k = 0; k < NCH; k++) copy[k].weight = 1.0f;
        c.max_resid_rms_rad = 10.0f;    /* only comparing accuracy here */
        c.min_keep_frac = 0.0f;
        ranging_estimate(&c, copy, NCH, &r);
        err_flat += fabs(r.range_m - 6.0);
        c = cfg();
    }
    CHECK(err_w < 0.7 * err_flat);
}

/* No tag: phases are pure noise. Must not report a valid range. */
static void test_pure_noise_rejected(void)
{
    ranging_cfg_t c = cfg();
    sim_rng_t rng;
    sim_rng_seed(&rng, 1234u);
    int false_ok = 0;
    for (int t = 0; t < 200; t++) {
        for (uint32_t k = 0; k < NCH; k++) {
            pts[k] = (ranging_point_t){(float)ch_freq(k),
                (float)(M_PI * (2.0 * sim_rng_uniform(&rng) - 1.0)), 1.0f};
        }
        ranging_result_t r;
        if (ranging_estimate(&c, pts, NCH, &r) == RANGING_OK) false_ok++;
    }
    CHECK_EQ_INT(false_ok, 0);
}

static void test_too_few_and_bad_input(void)
{
    ranging_cfg_t c = cfg();
    ranging_result_t r;
    make_sweep(3.0, 0.0, 1u);
    CHECK_EQ_INT(ranging_estimate(&c, pts, 5u, &r), RANGING_TOO_FEW_POINTS);
    CHECK(!r.valid);
    CHECK_EQ_INT(ranging_estimate(&c, pts, RANGING_MAX_POINTS + 1u, &r), RANGING_BAD_INPUT);
    CHECK_EQ_INT(ranging_estimate(NULL, pts, NCH, &r), RANGING_BAD_INPUT);
    CHECK_EQ_INT(ranging_estimate(&c, pts, NCH, NULL), RANGING_BAD_INPUT);

    /* NaN readings are skipped, not propagated */
    make_sweep(3.0, 0.0, 2u);
    pts[3].phase_rad = NAN;
    pts[4].weight = NAN;
    CHECK_EQ_INT(ranging_estimate(&c, pts, NCH, &r), RANGING_OK);
    CHECK_EQ_INT(r.n_input, NCH - 2u);
    CHECK_NEAR(r.range_m, 3.0, 0.01);
}

/* Without calibration the answer includes the scanner's internal delay. */
static void test_calibration_offset(void)
{
    ranging_cfg_t c;
    ranging_default_cfg(&c);     /* cal_delay_s = 0 */
    ranging_result_t r;
    make_sweep(3.0, 0.0, 3u);
    ranging_estimate(&c, pts, NCH, &r);
    CHECK_NEAR(r.delay_s, 2.0 * 3.0 / SIM_C_M_PER_S + SYS_DELAY, 0.1e-9);
    CHECK_NEAR(r.range_m, 3.0 + 0.5 * SIM_C_M_PER_S * SYS_DELAY, 0.01);
}

int main(void)
{
    RUN(test_exact_phases);
    RUN(test_noise_matches_reported_std);
    RUN(test_random_outliers_dropped);
    RUN(test_flipped_channels_dropped);
    RUN(test_missing_channels);
    RUN(test_weights_used);
    RUN(test_pure_noise_rejected);
    RUN(test_too_few_and_bad_input);
    RUN(test_calibration_offset);
    return UNIT_SUMMARY();
}
