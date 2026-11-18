/*
 * Stage 8 (loc/loc_track.c): bearing from strength vs. heading, range filter,
 * warmer/colder, lost/found status.
 *
 * Antenna model for the tests: strength falls off as the scanner turns away
 * from the tag, like a patch antenna (~90 deg wide main beam, weak back side).
 * The real pattern has to be measured; the tests only rely on "strongest when
 * pointed at the tag".
 */
#include "ctrlf_params.h"
#include "loc_track.h"
#include "sim_signal.h"
#include "unit.h"

static double ang_diff(double a, double b)
{
    double d = fmod(a - b + 540.0, 360.0) - 180.0;
    return d;
}

static double pattern(double off_deg)
{
    const double c = cos(off_deg * M_PI / 180.0);
    return (c > 0 ? pow(c, 1.5) : 0.0) + 0.1;
}

/* The user sweeps the scanner from (center - half) to (center + half) and
 * back, 'passes' times, one reading every 50 ms. Returns the end time. */
static uint32_t sweep(loc_track_t *t, uint32_t t0, double tag_bearing, double center,
                      double half, int passes, double noise, uint32_t seed)
{
    sim_rng_t rng;
    sim_rng_seed(&rng, seed);
    uint32_t now = t0;
    const int steps = 40;
    for (int p = 0; p < passes; p++) {
        for (int k = 0; k <= steps; k++) {
            const double f = (p % 2 == 0) ? (double)k / steps : 1.0 - (double)k / steps;
            const double h = center - half + 2.0 * half * f;
            const double amp = 5e-3 * pattern(ang_diff(h, tag_bearing)) * (1.0 + noise * sim_rng_normal(&rng));
            loc_add_strength(t, now, (float)fmod(h + 720.0, 360.0), (float)amp, 100.0f);
            now += 50u;
        }
    }
    return now;
}

static void test_bearing_found(void)
{
    const double bearings[] = {130.0, 355.0, 5.0, 247.0};
    for (unsigned i = 0; i < 4; i++) {
        loc_cfg_t cfg;
        loc_default_cfg(&cfg);
        loc_track_t t;
        loc_init(&t, &cfg);
        const uint32_t now = sweep(&t, 1000u, bearings[i], bearings[i] + 15.0, 80.0, 3, 0.05, i + 1u);
        loc_estimate_t e;
        loc_estimate(&t, now, &e);
        CHECK(e.bearing_valid);
        CHECK_NEAR(ang_diff(e.bearing_deg, bearings[i]), 0.0, 7.0);
        CHECK(e.confidence_pct > 50.0f);
        CHECK_EQ_INT(e.status, LOC_TRACKING);
    }
}

/* Swept only to one side of the tag: the "peak" is just the edge of what was
 * seen, so no bearing yet. */
static void test_needs_both_sides(void)
{
    loc_cfg_t cfg;
    loc_default_cfg(&cfg);
    loc_track_t t;
    loc_init(&t, &cfg);
    const uint32_t now = sweep(&t, 0, 100.0, 160.0, 40.0, 2, 0.02, 9u);   /* 120..200 deg */
    loc_estimate_t e;
    loc_estimate(&t, now, &e);
    CHECK(!e.bearing_valid);
}

/* No direction information (same strength everywhere): no bearing. */
static void test_flat_no_bearing(void)
{
    loc_cfg_t cfg;
    loc_default_cfg(&cfg);
    loc_track_t t;
    loc_init(&t, &cfg);
    sim_rng_t rng;
    sim_rng_seed(&rng, 4u);
    uint32_t now = 0;
    for (int k = 0; k < 200; k++, now += 50u) {
        loc_add_strength(&t, now, (float)(k * 9 % 360), (float)(3e-3 * (1.0 + 0.05 * sim_rng_normal(&rng))), 50.0f);
    }
    loc_estimate_t e;
    loc_estimate(&t, now, &e);
    CHECK(!e.bearing_valid);
}

/* The tag was moved: old readings fade and the new direction wins. */
static void test_old_readings_fade(void)
{
    loc_cfg_t cfg;
    loc_default_cfg(&cfg);
    loc_track_t t;
    loc_init(&t, &cfg);
    sweep(&t, 0, 60.0, 60.0, 90.0, 3, 0.03, 5u);
    sweep(&t, 30000u, 220.0, 220.0, 90.0, 3, 0.03, 6u);
    loc_estimate_t e;
    loc_estimate(&t, 36500u, &e);
    CHECK(e.bearing_valid);
    CHECK_NEAR(ang_diff(e.bearing_deg, 220.0), 0.0, 8.0);
}

static void test_arrow(void)
{
    CHECK_NEAR(loc_arrow_deg(130.0f, 100.0f), 30.0, 1e-4);
    CHECK_NEAR(loc_arrow_deg(10.0f, 350.0f), 20.0, 1e-4);
    CHECK_NEAR(loc_arrow_deg(350.0f, 10.0f), 340.0, 1e-4);
}

static ranging_result_t rr(float m, float sd)
{
    ranging_result_t r = {0};
    r.valid = true;
    r.status = RANGING_OK;
    r.range_m = m;
    r.range_std_m = sd;
    return r;
}

/* Noisy ranges at a fixed distance: filtered value settles, tighter than each
 * input. One wild range is rejected. */
static void test_range_filter(void)
{
    loc_cfg_t cfg;
    loc_default_cfg(&cfg);
    loc_track_t t;
    loc_init(&t, &cfg);
    sim_rng_t rng;
    sim_rng_seed(&rng, 8u);
    uint32_t now = 0;
    for (int k = 0; k < 30; k++, now += 500u) {
        ranging_result_t r = rr((float)(4.0 + 0.1 * sim_rng_normal(&rng)), 0.1f);
        loc_add_range(&t, now, &r);
    }
    now -= 500u;                           /* time of the last range */
    ranging_result_t wild = rr(10.0f, 0.1f);
    loc_add_range(&t, now, &wild);
    CHECK_EQ_INT(t.n_range_rejected, 1);
    loc_estimate_t e;
    loc_estimate(&t, now, &e);
    CHECK(e.range_valid);
    CHECK_NEAR(e.range_m, 4.0, 0.1);
    /* tighter than one input (0.1 m + 5 cm floor = 0.112 m) */
    CHECK(e.range_std_m < 0.105f);
    /* between updates the uncertainty grows (honest), but the trend holds */
    loc_estimate(&t, now + 450u, &e);
    CHECK(e.range_std_m > 0.105f);
    CHECK_EQ_INT(e.trend, LOC_TREND_STEADY);

    ranging_result_t bad = rr(1.0f, 0.1f);
    bad.valid = false;                     /* invalid results are ignored */
    loc_add_range(&t, now + 100u, &bad);
    CHECK_EQ_INT(t.n_range_rejected, 1);
}

static void test_warmer_colder(void)
{
    const double speeds[] = {-0.5, 0.5};
    const loc_trend_t want[] = {LOC_TREND_WARMER, LOC_TREND_COLDER};
    for (unsigned i = 0; i < 2; i++) {
        loc_cfg_t cfg;
        loc_default_cfg(&cfg);
        loc_track_t t;
        loc_init(&t, &cfg);
        sim_rng_t rng;
        sim_rng_seed(&rng, 20u + i);
        uint32_t now = 0;
        for (int k = 0; k < 16; k++, now += 500u) {
            ranging_result_t r = rr((float)(6.0 + speeds[i] * now * 1e-3 + 0.05 * sim_rng_normal(&rng)), 0.05f);
            loc_add_range(&t, now, &r);
        }
        loc_estimate_t e;
        loc_estimate(&t, now - 500u, &e);
        CHECK_EQ_INT(e.trend, want[i]);
        CHECK_NEAR(e.speed_mps, speeds[i], 0.15);
        CHECK_EQ_INT(t.n_range_rejected, 0);
    }
}

static void test_status_flow(void)
{
    loc_cfg_t cfg;
    loc_default_cfg(&cfg);
    loc_track_t t;
    loc_init(&t, &cfg);
    loc_estimate_t e;
    loc_estimate(&t, 0, &e);
    CHECK_EQ_INT(e.status, LOC_SEARCHING);

    ranging_result_t r = rr(2.0f, 0.05f);
    loc_add_range(&t, 1000u, &r);
    loc_estimate(&t, 1500u, &e);
    CHECK_EQ_INT(e.status, LOC_TRACKING);

    loc_estimate(&t, 1000u + CTRLF_LOST_TIMEOUT_MS + 100u, &e);   /* TIDR 6.3 */
    CHECK_EQ_INT(e.status, LOC_LOST);

    for (uint32_t k = 0; k < 10u; k++) {                          /* walk up to it */
        r = rr(2.0f - 0.18f * (float)k, 0.05f);
        loc_add_range(&t, 3000u + 300u * k, &r);
    }
    loc_estimate(&t, 3000u + 300u * 9u, &e);
    CHECK(e.range_m < cfg.found_range_m);
    CHECK_EQ_INT(e.status, LOC_FOUND);

    /* weak strength readings don't count as "alive" */
    loc_init(&t, &cfg);
    loc_add_strength(&t, 100u, 0.0f, 1e-3f, 0.5f);
    loc_estimate(&t, 200u, &e);
    CHECK_EQ_INT(e.status, LOC_SEARCHING);
}

int main(void)
{
    RUN(test_bearing_found);
    RUN(test_needs_both_sides);
    RUN(test_flat_no_bearing);
    RUN(test_old_readings_fade);
    RUN(test_arrow);
    RUN(test_range_filter);
    RUN(test_warmer_colder);
    RUN(test_status_flow);
    return UNIT_SUMMARY();
}
