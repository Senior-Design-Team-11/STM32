//Range 
#include "ranging.h"
#include "ctrlf_params.h"

#include <math.h>
#include <stddef.h>

#define C_M_PER_S        299792458.0f
#define TWO_PI           6.28318530717958647692f
#define MAX_FIT_ROUNDS   5u   // outlier rejection: refit at most this many times

//Frequencies are handled as MHz offsets from the middle of the sweep. 
// Absolute frequencies (9e8) times delays would lose too much precision in float.
#define HZ_PER_MHZ       1.0e6f

// default ranging settings search window outlier limits and how good a fit has to be to trust it
void ranging_default_cfg(ranging_cfg_t *cfg)
{
    //Unambiguous delay is 1 / channel spacing (2 us at 500 kHz), so the search window 
    //must stay below that. 1.5 us covers ~30 m of range plus up to ~1.3 us of delay inside the scanner 
    // (the SAW filter is the big one).
    cfg->tau_min_s         = 0.0f;
    cfg->tau_max_s         = 0.75f / (float)CTRLF_CH_SPACING_HZ;   /* 1.5 us */
    cfg->tau_step_s        = 2.0e-9f;    //main lobe is ~1/24.5 MHz = 40 ns wide *
    cfg->cal_delay_s       = 0.0f;       // TODO: measure ltr
    cfg->outlier_rad       = 0.8f;       // ~45 deg
    cfg->min_points        = 10u;
    cfg->min_keep_frac     = 0.6f;
    cfg->max_resid_rms_rad = 0.5f;
    cfg->max_range_std_m   = 0.5f;
}

// wraps an angle back into -pi to pi
static float wrap_pi(float a)
{
    a = fmodf(a + (TWO_PI / 2.0f), TWO_PI);
    if (a <= 0.0f) {
        a += TWO_PI;
    }
    return a - (TWO_PI / 2.0f);
}

// checks a channels reading has a real weight and no nan or inf values
static bool usable(const ranging_point_t *p)
{
    return p->weight > 0.0f && isfinite(p->weight) &&
           isfinite(p->phase_rad) && isfinite(p->freq_hz);
}

// moves the usable readings to the front and sorts them by freq returns how many there are
static uint32_t compact_and_sort(ranging_point_t *pts, uint32_t n)
{
    uint32_t m = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (usable(&pts[i])) {
            pts[m++] = pts[i];
        }
    }
    for (uint32_t i = 1; i < m; i++) {
        ranging_point_t key = pts[i];
        uint32_t j = i;
        while (j > 0 && pts[j - 1u].freq_hz > key.freq_hz) {
            pts[j] = pts[j - 1u];
            j--;
        }
        pts[j] = key;
    }
    return m;
}

//Step 1, coarse search. For each trial delay tau, rotate every reading by
//+2*pi*x*tau (undoing the slope that delay would cause) and add them up.
//At the right tau they all point the same way and the sum is largest.
//Returns the best tau and the sum's angle at that tau (the line's offset).
//The rotation for each step is applied by multiplying with a fixed phasor,
//so the inner loop is 4 multiplies per reading instead of a sin/cos.
 
// step 1 try every possible delay and keep the one that lines up all the phases best (see the comment above)
static void coarse_search(const ranging_cfg_t *cfg, const ranging_point_t *pts,
                          const float *x_mhz, uint32_t m,
                          float *tau_best, float *offset_best)
{
    float re[RANGING_MAX_POINTS], im[RANGING_MAX_POINTS];      /* current phasor */
    float step_re[RANGING_MAX_POINTS], step_im[RANGING_MAX_POINTS];

    const float dtheta_per_mhz = TWO_PI * cfg->tau_step_s * HZ_PER_MHZ;
    for (uint32_t k = 0; k < m; k++) {
        const float a0 = pts[k].phase_rad + TWO_PI * x_mhz[k] * cfg->tau_min_s * HZ_PER_MHZ;
        re[k] = pts[k].weight * cosf(a0);
        im[k] = pts[k].weight * sinf(a0);
        step_re[k] = cosf(dtheta_per_mhz * x_mhz[k]);
        step_im[k] = sinf(dtheta_per_mhz * x_mhz[k]);
    }

    const uint32_t n_steps =
        (uint32_t)((cfg->tau_max_s - cfg->tau_min_s) / cfg->tau_step_s) + 1u;
    float best_pow = -1.0f;
    *tau_best = cfg->tau_min_s;
    *offset_best = 0.0f;

    for (uint32_t s = 0; s < n_steps; s++) {
        float sr = 0.0f, si = 0.0f;
        for (uint32_t k = 0; k < m; k++) {
            sr += re[k];
            si += im[k];
            const float nr = re[k] * step_re[k] - im[k] * step_im[k];
            im[k]          = re[k] * step_im[k] + im[k] * step_re[k];
            re[k]          = nr;
        }
        const float pow = sr * sr + si * si;
        if (pow > best_pow) {
            best_pow = pow;
            *tau_best = cfg->tau_min_s + (float)s * cfg->tau_step_s;
            *offset_best = atan2f(si, sr);
        }
    }
}

typedef struct {
    float a, b; //line: phase = a + b * x_mhz
    float sw; //sum of weights
    float swr2; //sum of weight * residual^2
    float sxx; //sum of weight * (x - mean x)^2
    uint32_t n; //points in the fit
} fit_t;

// fits a straight line through phase vs freq giving the trusted channels more say
static bool wls_fit(const ranging_point_t *pts, const float *x, const float *u,
                    const bool *keep, uint32_t m, fit_t *f)
{
    float sw = 0.0f, swx = 0.0f, swu = 0.0f;
    uint32_t n = 0;
    for (uint32_t k = 0; k < m; k++) {
        if (keep[k]) {
            sw  += pts[k].weight;
            swx += pts[k].weight * x[k];
            swu += pts[k].weight * u[k];
            n++;
        }
    }
    if (n < 3u || sw <= 0.0f) {
        return false;
    }
    const float xm = swx / sw, um = swu / sw;
    float sxx = 0.0f, sxu = 0.0f;
    for (uint32_t k = 0; k < m; k++) {
        if (keep[k]) {
            const float dx = x[k] - xm;
            sxx += pts[k].weight * dx * dx;
            sxu += pts[k].weight * dx * (u[k] - um);
        }
    }
    if (sxx <= 0.0f) {
        return false;    // all points at one frequency: no slope
    }
    f->b = sxu / sxx;
    f->a = um - f->b * xm;
    f->sw = sw;
    f->sxx = sxx;
    f->n = n;

    float swr2 = 0.0f;
    for (uint32_t k = 0; k < m; k++) {
        if (keep[k]) {
            const float r = u[k] - (f->a + f->b * x[k]);
            swr2 += pts[k].weight * r * r;
        }
    }
    f->swr2 = swr2;
    return true;
}

// sanity checks the settings so a bad config cant make the search loop run forever
static bool cfg_ok(const ranging_cfg_t *c)
{
    return c->tau_step_s > 0.0f && c->tau_max_s >= c->tau_min_s &&
           (c->tau_max_s - c->tau_min_s) / c->tau_step_s < 100000.0f &&
           c->outlier_rad > 0.0f;
}

// the main stage 7 step takes phase on each channel fits a line and turns its slope into a distance
// also rejects outliers and says if the answer is good enough to trust
ranging_status_t ranging_estimate(const ranging_cfg_t *cfg, ranging_point_t *pts, uint32_t n, ranging_result_t *out)
{
    if (out == NULL) {
        return RANGING_BAD_INPUT;
    }
    *out = (ranging_result_t){0};
    out->status = RANGING_BAD_INPUT;
    if (cfg == NULL || pts == NULL || n > RANGING_MAX_POINTS || !cfg_ok(cfg)) {
        return out->status;
    }

    const uint32_t m = compact_and_sort(pts, n);
    out->n_input = m;
    const uint32_t need = cfg->min_points > 3u ? cfg->min_points : 3u;
    if (m < need) {
        out->status = RANGING_TOO_FEW_POINTS;
        return out->status;
    }

    // x = MHz from the middle of the sweep
    float x[RANGING_MAX_POINTS];
    const float f_mid = 0.5f * (pts[0].freq_hz + pts[m - 1u].freq_hz);
    for (uint32_t k = 0; k < m; k++) {
        x[k] = (pts[k].freq_hz - f_mid) / HZ_PER_MHZ;
    }

    // Step 1: coarse line 
    float tau0, a0;
    coarse_search(cfg, pts, x, m, &tau0, &a0);
    float a = a0;
    float b = -TWO_PI * tau0 * HZ_PER_MHZ;   /* rad per MHz */

    // Steps 2-3: unwrap around the current line, fit, drop outliers, repeat
    float u[RANGING_MAX_POINTS];
    bool keep[RANGING_MAX_POINTS];
    fit_t fit = {0};
    bool have_fit = false;

    for (uint32_t round = 0; round < MAX_FIT_ROUNDS; round++) {
        bool changed = false;
        for (uint32_t k = 0; k < m; k++) {
            const float line = a + b * x[k];
            const float r = wrap_pi(pts[k].phase_rad - line);
            u[k] = line + r;
            const bool kk = fabsf(r) <= cfg->outlier_rad;
            if (round == 0u || kk != keep[k]) {
                changed = true;
            }
            keep[k] = kk;
        }
        if (!changed) {
            break;
        }
        if (!wls_fit(pts, x, u, keep, m, &fit)) {
            have_fit = false;
            break;
        }
        have_fit = true;
        a = fit.a;
        b = fit.b;
    }

    if (!have_fit) {
        out->status = RANGING_TOO_FEW_POINTS;
        return out->status;
    }

    //Results. Weights are treated as relative (only their ratios matter), so
    //the noise level comes from the leftover error, not from the weights
    const float tau = -b / (TWO_PI * HZ_PER_MHZ);
    const float sigma2 = fit.swr2 / (float)(fit.n - 2u);
    const float b_std = sqrtf(sigma2 / fit.sxx);
    const float tau_std = b_std / (TWO_PI * HZ_PER_MHZ);

    out->n_used        = fit.n;
    out->delay_s       = tau;
    out->range_m       = 0.5f * C_M_PER_S * (tau - cfg->cal_delay_s);
    out->range_std_m   = 0.5f * C_M_PER_S * tau_std;
    out->resid_rms_rad = sqrtf(fit.swr2 / fit.sw);

    //Step 4: can it be trusted?
    if (fit.n < need) {
        out->status = RANGING_TOO_FEW_POINTS;
    } else if ((float)fit.n < cfg->min_keep_frac * (float)m ||
               out->resid_rms_rad > cfg->max_resid_rms_rad) {
        out->status = RANGING_POOR_FIT;
    } else if (!(out->range_std_m <= cfg->max_range_std_m)) {
        out->status = RANGING_UNCERTAIN;
    } else {
        out->status = RANGING_OK;
    }
    out->valid = (out->status == RANGING_OK);
    return out->status;
}
