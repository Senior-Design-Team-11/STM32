/*
 * Stage 4 (dsp/dsp_frontend.c): settle/blank discard, clipping, filter, decimation.
 */
#include "dsp_frontend.h"
#include "sim_pipe.h"
#include "unit.h"

#include <complex.h>
#include <string.h>

static dsp_fe_t fe;
static dsp_dwell_t dw, dw2;

/* |filter response| at f_hz, from the taps (input rate fs). */
static double fir_gain(double f_hz, double fs)
{
    const float *h = dsp_fe_taps();
    double complex acc = 0;
    for (uint32_t k = 0; k < DSP_FE_NUM_TAPS; k++) {
        acc += h[k] * cexp(-2.0 * I * M_PI * f_hz * k / fs);
    }
    return cabs(acc);
}

static void test_filter_shape(void)
{
    const double fs = CTRLF_ADC_RATE_HZ;
    dsp_fe_init(&fe, (float)fs);
    const float *h = dsp_fe_taps();
    double sum = 0;
    for (uint32_t k = 0; k < DSP_FE_NUM_TAPS; k++) {
        sum += h[k];
        CHECK_NEAR(h[k], h[DSP_FE_NUM_TAPS - 1u - k], 1e-7);   /* symmetric */
    }
    CHECK_NEAR(sum, 1.0, 1e-5);
    CHECK_NEAR(fir_gain(2133, fs), 1.0, 0.01);       /* tone */
    CHECK_NEAR(fir_gain(4267, fs), 1.0, 0.02);       /* 2nd harmonic (used by Stages 5, 6) */
    CHECK(fir_gain(10700, fs) > 0.85);               /* 5th harmonic: not used, just not removed */
    /* bands that fold onto 0..10 kHz after keeping every 4th sample */
    for (double f = 115e3; f <= 135e3; f += 2e3) {
        CHECK(20 * log10(fir_gain(f, fs)) < -60.0);
    }
}

/* 10 ms in, first 1 ms dropped -> exactly 9 ms out at 125 kS/s. */
static void test_settle_dropped(void)
{
    sim_cfg_t c;
    sim_default_cfg(&c);
    c.n = 5000u;
    dsp_fe_init(&fe, (float)c.fs_hz);
    sim_pipe_dwell(&c, &fe, &dw);
    CHECK_EQ_INT(dw.n, 1125);
    CHECK_NEAR(dw.fs_hz, 125000.0, 0.1);
    CHECK_EQ_INT(dw.overflow, 0);
}

/* Splitting the same data into different block sizes gives the same output. */
static void test_block_size_doesnt_matter(void)
{
    sim_cfg_t c;
    sim_default_cfg(&c);
    c.n = 5000u;
    dsp_fe_init(&fe, (float)c.fs_hz);
    sim_pipe_dwell(&c, &fe, &dw);
    uint32_t n;
    const int16_t *iq = sim_pipe_last_iq(&n);

    const uint32_t sizes[] = {4u, 100u, 1024u, 5000u};
    for (unsigned s = 0; s < 4; s++) {
        dsp_fe_reset(&fe);
        dsp_dwell_clear(&dw2, 125000.0f);
        for (uint32_t k = 0; k < n; k += sizes[s]) {
            const uint32_t m = (n - k < sizes[s]) ? n - k : sizes[s];
            CHECK_EQ_INT(dsp_fe_process(&fe, &iq[2 * k], m, false, &dw2), DSP_FE_OK);
        }
        CHECK_EQ_INT(dw2.n, dw.n);
        CHECK(memcmp(dw.i, dw2.i, dw.n * sizeof(float)) == 0);
        CHECK(memcmp(dw.q, dw2.q, dw.n * sizeof(float)) == 0);
    }
}

static void test_blank_blocks(void)
{
    static int16_t iq[2 * 4000];
    memset(iq, 0, sizeof iq);
    dsp_fe_init(&fe, CTRLF_ADC_RATE_HZ);
    dsp_dwell_clear(&dw, 125000.0f);
    dsp_fe_process(&fe, iq, 1000, false, &dw);   /* settle: 500 dropped */
    const uint32_t after_settle = dw.n;
    CHECK_EQ_INT(after_settle, 125);
    dsp_fe_process(&fe, iq, 1000, true, &dw);    /* blank: nothing kept */
    CHECK_EQ_INT(dw.n, after_settle);
    dsp_fe_process(&fe, iq, 1000, false, &dw);
    CHECK_EQ_INT(dw.n, after_settle + 250);
}

/* Clipping during the hop spike doesn't count; clipping later does. */
static void test_clipping(void)
{
    sim_cfg_t c;
    sim_default_cfg(&c);
    c.n = 5000u;
    c.leak_prev_i_v = c.leak_i_v - 4.0;          /* huge hop step: clips at the start */
    dsp_fe_init(&fe, (float)c.fs_hz);
    CHECK(sim_pipe_dwell(&c, &fe, &dw) > 0);     /* simulator did clip */
    CHECK_EQ_INT(dw.clipped, 0);                 /* but only inside the settle time */

    static int16_t iq[2 * 1000];
    memset(iq, 0, sizeof iq);
    iq[2 * 900] = 32767;
    dsp_fe_reset(&fe);
    dsp_dwell_clear(&dw, 125000.0f);
    dsp_fe_process(&fe, iq, 1000, false, &dw);
    CHECK_EQ_INT(dw.clipped, 1);
}

static void test_bad_args(void)
{
    int16_t iq[16] = {0};
    dsp_fe_init(&fe, CTRLF_ADC_RATE_HZ);
    dsp_dwell_clear(&dw, 125000.0f);
    CHECK_EQ_INT(dsp_fe_process(&fe, iq, 3, false, &dw), DSP_FE_BAD_ARGS);
    CHECK_EQ_INT(dsp_fe_process(&fe, NULL, 4, false, &dw), DSP_FE_BAD_ARGS);
    CHECK_EQ_INT(dsp_fe_process(&fe, iq, 0, false, &dw), DSP_FE_OK);
}

static void test_dwell_overflow_counted(void)
{
    static int16_t iq[2 * 10000];
    memset(iq, 0, sizeof iq);
    dsp_fe_init(&fe, CTRLF_ADC_RATE_HZ);
    dsp_dwell_clear(&dw, 125000.0f);
    dsp_fe_process(&fe, iq, 10000, false, &dw);  /* 2375 outputs > 2048 */
    CHECK_EQ_INT(dw.n, DSP_DWELL_MAX);
    CHECK_EQ_INT(dw.overflow, (10000 - 500) / 4 - DSP_DWELL_MAX);
}

int main(void)
{
    RUN(test_filter_shape);
    RUN(test_settle_dropped);
    RUN(test_block_size_doesnt_matter);
    RUN(test_blank_blocks);
    RUN(test_clipping);
    RUN(test_bad_args);
    RUN(test_dwell_overflow_counted);
    return UNIT_SUMMARY();
}
