/*
 * Stage 6: Measure each channel. See dsp_measure.h for the idea.
 *
 * Math notes (why step 3 works):
 *   The tag's on/off pattern s(t) is a pulse of width d*T every T seconds.
 *   Its Fourier coefficients are
 *       c_k = e^{-j k w t0} * e^{-j pi k d} * sin(pi k d) / (pi k)
 *   where t0 (when the blink started) is unknown. The receiver sees
 *   I = u_I * s(t), Q = u_Q * s(t) (u = the tag's I/Q step), both passed
 *   through the same analog high-pass H(f). Projecting the lock-in results
 *   onto the measured line direction gives P_k = +/-|u| * 2 c_k H(k f).
 *   In R = P_2 / P_1^2 the unknown t0 cancels:
 *       R = +/- (1 / 2|u|) * pi * cot(pi d) * H(2f) / H(f)^2
 *   so the angle of R is known in advance, up to the +/- sign, and that sign is
 *   exactly the 180 deg ambiguity. For d = 1/3, cot(pi d) = 0.577 (not 0), so it
 *   can be decided. For d = 1/2 it would be 0 and the sign would be lost.
 */
#include "dsp_measure.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

static float s_win[DSP_DWELL_MAX];

typedef struct { float re, im; } cpx_t;

// default settings duty cycle high pass corner and the snr limits from ctrlf_params.h
void dsp_measure_default_cfg(dsp_meas_cfg_t *cfg)
{
    cfg->duty            = CTRLF_PILOT_DUTY;
    cfg->hpf_hz          = CTRLF_RX_HPF_HZ;
    cfg->min_snr         = CTRLF_DSP_MEAS_MIN_SNR;
    cfg->snr_cap         = CTRLF_DSP_MEAS_SNR_CAP;
    cfg->min_sign_margin = CTRLF_DSP_SIGN_MIN_MARGIN;
    cfg->min_samples     = 256u;
}

// little complex number helpers multiply conjugate and magnitude squared
static cpx_t cmul(cpx_t a, cpx_t b) { return (cpx_t){a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re}; }
static cpx_t cconj(cpx_t a)         { return (cpx_t){a.re, -a.im}; }
static float cabs2(cpx_t a)         { return a.re * a.re + a.im * a.im; }

/*
 * Lock-in on I and Q at frequency f: 2 * sum(w x e^{-j w k}) / sum(w).
 * The reference wave is made by repeatedly rotating a unit phasor, renormalized
 * every 256 steps so float rounding can't make it grow or shrink.
 */
// lock in measurement basically asks how much of freq f is in the signal and at what phase for both I and Q
static void lockin(const float *x, const float *y, uint32_t n, float mx, float my,
                   float f_over_fs, float wsum, cpx_t *a, cpx_t *b)
{
    const float d = -2.0f * PI * f_over_fs;
    const float rc = cosf(d), rs = sinf(d);
    float c = 1.0f, s = 0.0f;
    float ar = 0, ai = 0, br = 0, bi = 0;
    for (uint32_t k = 0; k < n; k++) {
        const float wx = s_win[k] * (x[k] - mx);
        const float wy = s_win[k] * (y[k] - my);
        ar += wx * c;  ai += wx * s;
        br += wy * c;  bi += wy * s;
        const float nc = c * rc - s * rs;
        s = c * rs + s * rc;
        c = nc;
        if ((k & 255u) == 255u) {
            const float g = 1.0f / sqrtf(c * c + s * s);
            c *= g;
            s *= g;
        }
    }
    const float scale = 2.0f / wsum;
    *a = (cpx_t){ar * scale, ai * scale};
    *b = (cpx_t){br * scale, bi * scale};
}

// the analog high pass filters response at freq f so we can undo its effect on amplitude and phase
static cpx_t hpf(float f, float fc)
{
    if (fc <= 0.0f) {
        return (cpx_t){1.0f, 0.0f};
    }
    const float x = f / fc;
    const float den = 1.0f + x * x;
    return (cpx_t){x * x / den, x / den};
}

// wraps an angle back into -pi to pi
static float wrap_pi(float a)
{
    while (a > PI) a -= 2.0f * PI;
    while (a <= -PI) a += 2.0f * PI;
    return a;
}

// the main stage 6 step measures the tags amplitude phase and snr on one channel at the tone freq
// uses the 2nd harmonic to pick the right one of two phases 180 apart then gives the channel a trust weight
bool dsp_measure(const dsp_meas_cfg_t *cfg, const dsp_dwell_t *dw, float tone_hz,
                 dsp_meas_t *out)
{
    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof *out);
    if (cfg == NULL || dw == NULL || dw->n < cfg->min_samples || dw->n > DSP_DWELL_MAX ||
        !(tone_hz > 0.0f) || !(dw->fs_hz > 4.0f * tone_hz)) {
        out->flags = DSP_MEAS_F_TOO_SHORT;
        return false;
    }
    const uint32_t n = dw->n;
    const float fs = dw->fs_hz;

    /* window (periodic Hann) and dwell mean */
    float wsum = 0.0f, mx = 0.0f, my = 0.0f;
    for (uint32_t k = 0; k < n; k++) {
        s_win[k] = 0.5f - 0.5f * cosf(2.0f * PI * (float)k / (float)n);
        wsum += s_win[k];
        mx += dw->i[k];
        my += dw->q[k];
    }
    mx /= (float)n;
    my /= (float)n;

    /* 1. lock-in at the tone and its 2nd harmonic */
    cpx_t a1, b1, a2, b2;
    lockin(dw->i, dw->q, n, mx, my, tone_hz / fs, wsum, &a1, &b1);
    lockin(dw->i, dw->q, n, mx, my, 2.0f * tone_hz / fs, wsum, &a2, &b2);

    /* 4. noise: same lock-in at f +/- 3 and 4 slots (slot = fs / n) */
    static const int offs[4] = {-4, -3, 3, 4};
    float noise = 0.0f;
    for (unsigned j = 0; j < 4u; j++) {
        cpx_t na, nb;
        const float fn = tone_hz + (float)offs[j] * fs / (float)n;
        lockin(dw->i, dw->q, n, mx, my, fn / fs, wsum, &na, &nb);
        noise += cabs2(na) + cabs2(nb);
    }
    noise *= 0.25f;
    const float p1 = cabs2(a1) + cabs2(b1);
    const float p2 = cabs2(a2) + cabs2(b2);
    out->snr      = (noise > 0.0f) ? fmaxf(p1 / noise - 1.0f, 0.0f) : 0.0f;
    out->harm_snr = (noise > 0.0f) ? fmaxf(p2 / noise - 1.0f, 0.0f) : 0.0f;

    /* 2. direction of the line, mod 180 deg: principal axis of the 2x2 matrix
     *    [|a|^2, Re(a b*); Re(a b*), |b|^2]. Works even if a or b is ~0. */
    const float rab = cmul(a1, cconj(b1)).re;
    float theta = 0.5f * atan2f(2.0f * rab, cabs2(a1) - cabs2(b1));
    const float ct = cosf(theta), st = sinf(theta);

    /* project both harmonics onto that direction */
    const cpx_t P1 = {a1.re * ct + b1.re * st, a1.im * ct + b1.im * st};
    const cpx_t P2 = {a2.re * ct + b2.re * st, a2.im * ct + b2.im * st};

    /* 3. 180 deg choice: compare angle of P2 / P1^2 with the expected angle */
    const cpx_t H1 = hpf(tone_hz, cfg->hpf_hz);
    const cpx_t H2 = hpf(2.0f * tone_hz, cfg->hpf_hz);
    const float cot = cosf(PI * cfg->duty) / sinf(PI * cfg->duty);
    const cpx_t H1sq = cmul(H1, H1);
    /* expected R direction: cot * H2 / H1^2 = cot * H2 * conj(H1^2) / |H1^2|^2 */
    cpx_t r_exp = cmul(H2, cconj(H1sq));
    r_exp.re *= cot;
    r_exp.im *= cot;
    /* observed R = P2 / P1^2, direction only: P2 * conj(P1^2) */
    const cpx_t r_obs = cmul(P2, cconj(cmul(P1, P1)));
    const float dot = r_obs.re * r_exp.re + r_obs.im * r_exp.im;
    const float mag = sqrtf(cabs2(r_obs) * cabs2(r_exp));
    out->sign_margin = (mag > 0.0f) ? fabsf(dot) / mag : 0.0f;
    if (dot < 0.0f) {
        theta += PI;
    }
    out->phase_rad = wrap_pi(theta);

    /* amplitude of the tag's I/Q step: |P1| = 2 |u| |c1| |H1| */
    const float c1 = sinf(PI * cfg->duty) / PI;
    const float h1 = sqrtf(cabs2(H1));
    out->amp_v = sqrtf(cabs2(P1)) / (2.0f * c1 * h1);

    /* 5. weight */
    if (dw->clipped > 0u)  out->flags |= DSP_MEAS_F_CLIPPED;
    if (dw->overflow > 0u) out->flags |= DSP_MEAS_F_OVERFLOW;
    if (out->snr < cfg->min_snr) out->flags |= DSP_MEAS_F_LOW_SNR;
    if (out->sign_margin < cfg->min_sign_margin) out->flags |= DSP_MEAS_F_SIGN_UNSURE;
    out->weight = (out->flags & (DSP_MEAS_F_CLIPPED | DSP_MEAS_F_LOW_SNR | DSP_MEAS_F_SIGN_UNSURE))
                  ? 0.0f : fminf(out->snr, cfg->snr_cap);
    return out->weight > 0.0f;
}

// packs a measurement into the format the ranging code wants freq phase and weight
ranging_point_t dsp_meas_to_point(const dsp_meas_t *m, float rf_hz)
{
    return (ranging_point_t){rf_hz, m->phase_rad, m->weight};
}
