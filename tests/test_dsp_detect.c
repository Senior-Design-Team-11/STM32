/*
 * Stage 5 tone search (dsp/dsp_detect.c).
 */
#include "dsp_detect.h"
#include "sim_pipe.h"
#include "unit.h"

static dsp_fe_t fe;
static dsp_dwell_t dw;

static void dwell_for(sim_cfg_t *c)
{
    c->n = (uint32_t)(c->fs_hz * CTRLF_HOP_DWELL_MS / 1000.0);
    sim_pipe_dwell(c, &fe, &dw);
}

/* The tag's clock can be a few % off: the real frequency is found. */
static void test_finds_offset_tone(void)
{
    const double offs[] = {-0.045, -0.02, 0.0, 0.01, 0.03, 0.045};
    dsp_detect_cfg_t cfg;
    dsp_detect_default_cfg(&cfg);
    for (unsigned i = 0; i < sizeof offs / sizeof offs[0]; i++) {
        sim_cfg_t c;
        sim_default_cfg(&c);
        c.pilot_hz = CTRLF_PILOT_NOMINAL_HZ * (1.0 + offs[i]);
        c.pilot_t0_s = 1.7e-4 * i;
        dsp_fe_init(&fe, (float)c.fs_hz);
        dwell_for(&c);
        dsp_tone_t t;
        CHECK(dsp_detect_tone(&cfg, &dw, &t));
        CHECK_NEAR(t.freq_hz, c.pilot_hz, 5.0);
        CHECK(t.snr > 1000.0f);
        CHECK(t.harm_snr > 0.1f * t.snr);
    }
}

/* No tag: noise alone never looks like a tag. */
static void test_noise_only_never_present(void)
{
    dsp_detect_cfg_t cfg;
    dsp_detect_default_cfg(&cfg);
    int false_hits = 0;
    for (uint32_t s = 1; s <= 200; s++) {
        sim_cfg_t c;
        sim_default_cfg(&c);
        c.tag_amp_v = 0.0;
        c.noise_rms_v = 2e-3;
        c.seed = s;
        dsp_fe_init(&fe, (float)c.fs_hz);
        dwell_for(&c);
        dsp_tone_t t;
        if (dsp_detect_tone(&cfg, &dw, &t)) false_hits++;
    }
    CHECK_EQ_INT(false_hits, 0);
}

/* A plain sine wave in the search band (interference) has no 2nd harmonic: rejected. */
static void test_pure_sine_rejected(void)
{
    dsp_detect_cfg_t cfg;
    dsp_detect_default_cfg(&cfg);
    sim_rng_t rng;
    sim_rng_seed(&rng, 3u);
    dsp_dwell_clear(&dw, 125000.0f);
    for (uint32_t k = 0; k < 1125u; k++) {
        const double t = k / 125000.0;
        dw.i[k] = (float)(3e-3 * cos(2 * M_PI * 2150.0 * t) + 1e-4 * sim_rng_normal(&rng));
        dw.q[k] = (float)(2e-3 * cos(2 * M_PI * 2150.0 * t) + 1e-4 * sim_rng_normal(&rng));
    }
    dw.n = 1125u;
    dsp_tone_t t;
    CHECK(!dsp_detect_tone(&cfg, &dw, &t));
    CHECK(t.snr > 100.0f);              /* it is strong... */
    CHECK(t.harm_snr < 0.06f * t.snr);  /* ...but has no harmonic */
}

/* A weak tag is still found, and a weaker one is (correctly) not. */
static void test_weak_tag(void)
{
    dsp_detect_cfg_t cfg;
    dsp_detect_default_cfg(&cfg);
    int found_weak = 0, found_tiny = 0;
    for (uint32_t s = 1; s <= 50; s++) {
        sim_cfg_t c;
        sim_default_cfg(&c);
        c.noise_rms_v = 10e-3;           /* noise 2x the tag step */
        c.seed = s;
        dsp_fe_init(&fe, (float)c.fs_hz);
        dwell_for(&c);
        dsp_tone_t t;
        if (dsp_detect_tone(&cfg, &dw, &t)) {
            found_weak++;
            /* at this SNR the estimate scatters by ~10-20 Hz; Stage 6 is
             * fine with that (see test_tolerates_frequency_error) */
            CHECK_NEAR(t.freq_hz, c.pilot_hz, 40.0);
        }
        c.noise_rms_v = 100e-3;          /* noise 20x the tag step */
        dwell_for(&c);
        if (dsp_detect_tone(&cfg, &dw, &t)) found_tiny++;
    }
    CHECK(found_weak >= 48);
    CHECK(found_tiny <= 2);
}

static void test_bad_input(void)
{
    dsp_detect_cfg_t cfg;
    dsp_detect_default_cfg(&cfg);
    dsp_tone_t t;
    dsp_dwell_clear(&dw, 125000.0f);
    dw.n = 100u;                          /* too short */
    CHECK(!dsp_detect_tone(&cfg, &dw, &t));
    CHECK(!dsp_detect_tone(NULL, &dw, &t));
    CHECK(!dsp_detect_tone(&cfg, &dw, NULL));
}

int main(void)
{
    RUN(test_finds_offset_tone);
    RUN(test_noise_only_never_present);
    RUN(test_pure_sine_rejected);
    RUN(test_weak_tag);
    RUN(test_bad_input);
    return UNIT_SUMMARY();
}
