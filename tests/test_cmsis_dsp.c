/*
 * Checks that CMSIS-DSP builds and gives correct answers in the laptop build.
 * The tone test is a stand-in for the tag-tone search: find a ~2.13 kHz tone
 * with an FFT and check the peak lands in the right frequency bin.
 */
#include "dsp_math.h"
#include "unit.h"

#define FS_HZ   50000.0f   /* example decimated sample rate */
#define N_FFT   1024u

static float32_t buf[2u * N_FFT];  /* interleaved re, im */
static float32_t mag[N_FFT];

static uint32_t peak_bin(uint32_t nbins)
{
    float32_t max_val;
    uint32_t max_idx;
    arm_max_f32(mag, nbins, &max_val, &max_idx);
    return max_idx;
}

/* Real tone: the peak should be at tone_hz, within one bin. */
static void test_fft_finds_real_tone(void)
{
    const float32_t tone_hz = 2133.0f;
    for (uint32_t n = 0; n < N_FFT; n++) {
        buf[2u * n]      = arm_cos_f32(2.0f * PI * tone_hz * (float32_t)n / FS_HZ);
        buf[2u * n + 1u] = 0.0f;
    }
    arm_cfft_f32(&arm_cfft_sR_f32_len1024, buf, 0, 1);
    arm_cmplx_mag_f32(buf, mag, N_FFT);

    const uint32_t bin = peak_bin(N_FFT / 2u);  /* positive frequencies only */
    CHECK_NEAR((float32_t)bin * FS_HZ / (float32_t)N_FFT, tone_hz, FS_HZ / (float32_t)N_FFT);
}

/* Complex (I + jQ) tone at a negative frequency: the peak should land in the
 * upper half of the spectrum, which is how negative frequencies are stored. */
static void test_fft_complex_tone_sign(void)
{
    const float32_t tone_hz = -4266.0f;
    for (uint32_t n = 0; n < N_FFT; n++) {
        const float32_t ph = 2.0f * PI * tone_hz * (float32_t)n / FS_HZ;
        buf[2u * n]      = arm_cos_f32(ph);
        buf[2u * n + 1u] = arm_sin_f32(ph);
    }
    arm_cfft_f32(&arm_cfft_sR_f32_len1024, buf, 0, 1);
    arm_cmplx_mag_f32(buf, mag, N_FFT);

    const uint32_t bin = peak_bin(N_FFT);
    const float32_t freq = ((float32_t)bin - (float32_t)N_FFT) * FS_HZ / (float32_t)N_FFT;
    CHECK(bin > N_FFT / 2u);
    CHECK_NEAR(freq, tone_hz, FS_HZ / (float32_t)N_FFT);
}

static void test_basic_math(void)
{
    /* Not const: this CMSIS-DSP version (v1.5, CMSIS 5.4) takes non-const inputs. */
    float32_t a[4] = {1.0f, 2.0f, 3.0f, 4.0f};
    float32_t b[4] = {4.0f, 3.0f, 2.0f, 1.0f};
    float32_t dot, mean, root;

    arm_dot_prod_f32(a, b, 4, &dot);
    arm_mean_f32(a, 4, &mean);
    arm_sqrt_f32(2.0f, &root);

    CHECK_NEAR(dot, 20.0f, 1e-6);
    CHECK_NEAR(mean, 2.5f, 1e-6);
    CHECK_NEAR(root, 1.41421356f, 1e-6);
}

int main(void)
{
    RUN(test_basic_math);
    RUN(test_fft_finds_real_tone);
    RUN(test_fft_complex_tone_sign);
    return UNIT_SUMMARY();
}
