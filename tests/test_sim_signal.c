/*
 * Checks the fake receiver (tests/support/sim_signal.c) behaves like the
 * hardware spec says, so the DSP tests built on it can be trusted.
 */
#include "sim_signal.h"
#include "unit.h"

#include <complex.h>
#include <stdlib.h>
#include <string.h>

#define MAX_N 20000u
static int16_t ib[MAX_N], qb[MAX_N];

/* Complex amplitude of the tone at f_hz in x[start..n), in volts. */
static double complex tone(const int16_t *x, uint32_t start, uint32_t n,
                           double fs, double f_hz, double v_per_lsb)
{
    double complex acc = 0.0;
    for (uint32_t k = start; k < n; k++) {
        acc += (double)x[k] * cexp(-2.0 * I * M_PI * f_hz * (double)k / fs);
    }
    return 2.0 * acc * v_per_lsb / (double)(n - start);
}

static double wrap(double a)
{
    while (a > M_PI) a -= 2.0 * M_PI;
    while (a <= -M_PI) a += 2.0 * M_PI;
    return a;
}

/* The blink tone shows up at its frequency and 2x, but not 3x (1/3 duty). */
static void test_tone_and_harmonics(void)
{
    sim_cfg_t c;
    sim_default_cfg(&c);
    c.noise_rms_v = 0.0;
    c.pilot_hz = 2133.0 * 1.03;   /* tag clock 3% fast */
    c.n = 15000u;
    sim_generate(&c, ib, qb);
    const double vpl = sim_volts_per_lsb(&c);

    double m1 = 0, m2 = 0, m3 = 0;
    for (int ch = 0; ch < 2; ch++) {
        const int16_t *x = ch ? qb : ib;
        m1 += cabs(tone(x, 500, c.n, c.fs_hz, c.pilot_hz, vpl));
        m2 += cabs(tone(x, 500, c.n, c.fs_hz, 2.0 * c.pilot_hz, vpl));
        m3 += cabs(tone(x, 500, c.n, c.fs_hz, 3.0 * c.pilot_hz, vpl));
    }
    CHECK(m1 > 1e-3);
    CHECK(m2 > 0.3 * m1);          /* 2nd harmonic is strong */
    CHECK(m3 < 0.05 * m1);         /* 3rd is (nearly) missing */
    /* nominal frequency is now 3% off: much weaker than the real one */
    const double m_nom = cabs(tone(ib, 500, c.n, c.fs_hz, 2133.0, vpl));
    CHECK(m_nom < 0.2 * cabs(tone(ib, 500, c.n, c.fs_hz, c.pilot_hz, vpl)));
}

/*
 * The tone in I and in Q has the same timing, scaled by cos and sin of the
 * tag's RF angle. So Q's tone / I's tone is a real number equal to tan(angle).
 * This is the property Stage 6 relies on.
 */
static void test_iq_ratio_gives_rf_angle(void)
{
    const double ranges[] = {0.7, 2.0, 3.0, 6.3, 11.0};
    for (unsigned r = 0; r < sizeof ranges / sizeof ranges[0]; r++) {
        sim_cfg_t c;
        sim_default_cfg(&c);
        c.noise_rms_v = 0.0;
        c.range_m = ranges[r];
        c.pilot_t0_s = 1.234e-4 * (r + 1);   /* random blink timing */
        sim_generate(&c, ib, qb);
        const double vpl = sim_volts_per_lsb(&c);

        const double complex a = tone(ib, 500, c.n, c.fs_hz, c.pilot_hz, vpl);
        const double complex b = tone(qb, 500, c.n, c.fs_hz, c.pilot_hz, vpl);
        /* angle of the (ib, qb) direction, up to 180 deg */
        const double est = atan2(creal(b * conj(a)), creal(a * conj(a)));
        const double err = wrap(2.0 * (est - sim_tag_rf_phase(&c))) / 2.0;
        CHECK_NEAR(err, 0.0, 0.01);
        /* and Q's tone has no part out of step with I's */
        CHECK(fabs(cimag(b * conj(a))) < 1e-2 * cabs(a) * cabs(a));
    }
}

/* After a channel switch the leakage step decays: big at first, ~0 after 1 ms. */
static void test_hop_step_decays(void)
{
    sim_cfg_t c;
    sim_default_cfg(&c);
    c.noise_rms_v = 0.0;
    c.tag_amp_v = 0.0;
    c.leak_prev_i_v = c.leak_i_v - 0.2;
    c.n = 1000u;   /* 2 ms */
    sim_generate(&c, ib, qb);
    const double vpl = sim_volts_per_lsb(&c);
    CHECK_NEAR(ib[0] * vpl, 0.2, 0.01);
    CHECK(fabs(ib[499] * vpl) < 0.2 * 0.01);    /* 1 ms = ~10 time constants */
    CHECK(fabs(qb[0] * vpl) < 2 * vpl);          /* Q leakage didn't change */
}

/* Without the analog high-pass the leakage would show as a big DC value. */
static void test_hpf_removes_dc(void)
{
    sim_cfg_t c;
    sim_default_cfg(&c);
    c.noise_rms_v = 0.0;
    c.hpf_hz = 0.0;
    sim_generate(&c, ib, qb);
    CHECK_NEAR(ib[100] * sim_volts_per_lsb(&c), c.leak_i_v, 0.01);

    sim_default_cfg(&c);
    c.noise_rms_v = 0.0;
    c.tag_amp_v = 0.0;
    sim_generate(&c, ib, qb);
    CHECK(abs(ib[100]) <= 1);
}

static void test_noise_level_and_clipping(void)
{
    sim_cfg_t c;
    sim_default_cfg(&c);
    c.tag_amp_v = 0.0;
    c.noise_rms_v = 1e-3;
    c.n = 20000u;
    CHECK_EQ_INT(sim_generate(&c, ib, qb), 0);
    double s2 = 0;
    for (uint32_t k = 0; k < c.n; k++) s2 += (double)ib[k] * ib[k];
    CHECK_NEAR(sqrt(s2 / c.n) * sim_volts_per_lsb(&c), 1e-3, 0.05e-3);

    c.noise_rms_v = 0.0;
    c.leak_prev_i_v = c.leak_i_v - 4.0;   /* 4 V step: past full scale */
    c.n = 100u;
    CHECK(sim_generate(&c, ib, qb) > 0);
    CHECK_EQ_INT(ib[0], 32767);
}

static void test_same_seed_same_output(void)
{
    static int16_t ib2[MAX_N], qb2[MAX_N];
    sim_cfg_t c;
    sim_default_cfg(&c);
    sim_generate(&c, ib, qb);
    sim_generate(&c, ib2, qb2);
    CHECK(memcmp(ib, ib2, c.n * sizeof ib[0]) == 0);
    c.seed = 2u;
    sim_generate(&c, ib2, qb2);
    CHECK(memcmp(ib, ib2, c.n * sizeof ib[0]) != 0);
}

/* Moving the tag 1 cm changes the round-trip phase by ~22 deg at 915 MHz. */
static void test_phase_per_cm(void)
{
    const double d = wrap(sim_round_trip_phase(915e6, 3.00, 0, 0) -
                          sim_round_trip_phase(915e6, 3.01, 0, 0));
    CHECK_NEAR(d * 180.0 / M_PI, 21.98, 0.05);
}

int main(void)
{
    RUN(test_tone_and_harmonics);
    RUN(test_iq_ratio_gives_rf_angle);
    RUN(test_hop_step_decays);
    RUN(test_hpf_removes_dc);
    RUN(test_noise_level_and_clipping);
    RUN(test_same_seed_same_output);
    RUN(test_phase_per_cm);
    return UNIT_SUMMARY();
}
