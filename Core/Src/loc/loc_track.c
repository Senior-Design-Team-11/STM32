/*
 * Stage 8: Direction and output. See loc_track.h.
 */
#include "loc_track.h"
#include "ctrlf_params.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define BIN_DEG  (360.0f / (float)LOC_BINS)

// default tracker settings most of these are placeholders until we test with the real antennas
void loc_default_cfg(loc_cfg_t *c)
{
    c->strength_tau_s   = 8.0f;     /* PLACEHOLDER: how long a sweep is remembered */
    c->min_contrast     = 1.3f;     /* PLACEHOLDER: depends on the real antenna pattern */
    c->min_snr          = CTRLF_DSP_MEAS_MIN_SNR;
    c->range_accel      = 0.3f;     /* PLACEHOLDER: how quickly walking speed changes (m/s^2) */
    c->range_gate_sigma = 4.0f;
    c->trend_speed_mps  = 0.1f;
    c->found_range_m    = CTRLF_FOUND_RANGE_M;
    c->lost_timeout_ms  = CTRLF_LOST_TIMEOUT_MS;
}

// starts a fresh tracker empty strength map and no distance yet
void loc_init(loc_track_t *t, const loc_cfg_t *cfg)
{
    memset(t, 0, sizeof *t);
    t->cfg = *cfg;
}

// wraps an angle into 0 to 360
static float wrap360(float a)
{
    a = fmodf(a, 360.0f);
    return (a < 0.0f) ? a + 360.0f : a;
}

// the arrow angle on screen is just where the tag is minus where youre facing
float loc_arrow_deg(float bearing_deg, float heading_now_deg)
{
    return wrap360(bearing_deg - heading_now_deg);
}

// which of the 36 heading bins (10 deg each) a heading goes in
static uint32_t bin_of(float heading_deg)
{
    uint32_t b = (uint32_t)(wrap360(heading_deg + 0.5f * BIN_DEG) / BIN_DEG);
    return (b >= LOC_BINS) ? 0u : b;
}

// fades out a bins old readings based on how long ago they were so the map forgets stale data
static void decay_bin(loc_track_t *t, uint32_t b, uint32_t now_ms)
{
    const float dt = (float)(now_ms - t->bin_t_ms[b]) * 1e-3f;
    if (dt > 0.0f) {
        const float g = expf(-dt / t->cfg.strength_tau_s);
        t->bin_sw[b] *= g;
        t->bin_swa[b] *= g;
    }
    t->bin_t_ms[b] = now_ms;
}

// files one signal strength reading under the heading it was taken at skips it if the snr is too low
void loc_add_strength(loc_track_t *t, uint32_t t_ms, float heading_deg, float amp, float snr)
{
    if (!(snr >= t->cfg.min_snr) || !(amp >= 0.0f) || !isfinite(heading_deg)) {
        return;
    }
    const uint32_t b = bin_of(heading_deg);
    decay_bin(t, b, t_ms);
    t->bin_sw[b] += 1.0f;
    t->bin_swa[b] += amp;
    t->bin_seen[b] = true;
    t->ever_valid = true;
    t->last_valid_ms = t_ms;
}

/* ---- range Kalman filter: state [range, speed] ---- */

// kalman predict step moves the distance forward by speed x time and grows the uncertainty a bit
static void kf_predict(loc_track_t *t, uint32_t now_ms)
{
    const float dt = (float)(now_ms - t->kf_t_ms) * 1e-3f;
    if (dt <= 0.0f) return;
    t->x[0] += t->x[1] * dt;
    /* P = F P F^T + Q, F = [1 dt; 0 1], Q from random acceleration */
    const float p00 = t->P[0][0] + dt * (t->P[1][0] + t->P[0][1]) + dt * dt * t->P[1][1];
    const float p01 = t->P[0][1] + dt * t->P[1][1];
    const float p11 = t->P[1][1];
    const float q = t->cfg.range_accel * t->cfg.range_accel;
    t->P[0][0] = p00 + q * dt * dt * dt / 3.0f;
    t->P[0][1] = t->P[1][0] = p01 + q * dt * dt / 2.0f;
    t->P[1][1] = p11 + q * dt;
    t->kf_t_ms = now_ms;
}

// feeds a new distance from ranging into the kalman filter throws it out if its way off from what we expected
// (nothing calls this on the board yet since ranging isnt wired up)
void loc_add_range(loc_track_t *t, uint32_t t_ms, const ranging_result_t *r)
{
    if (r == NULL || !r->valid) {
        return;
    }
    /* never trust a range better than 5 cm (calibration, multipath) */
    const float R = r->range_std_m * r->range_std_m + 0.05f * 0.05f;
    if (!t->kf_init) {
        t->x[0] = r->range_m;
        t->x[1] = 0.0f;
        t->P[0][0] = R;
        t->P[0][1] = t->P[1][0] = 0.0f;
        t->P[1][1] = 1.0f;          /* speed unknown: ~1 m/s */
        t->kf_t_ms = t_ms;
        t->kf_init = true;
    } else {
        kf_predict(t, t_ms);
        const float y = r->range_m - t->x[0];
        const float S = t->P[0][0] + R;
        if (y * y > t->cfg.range_gate_sigma * t->cfg.range_gate_sigma * S) {
            t->n_range_rejected++;
            return;                 /* inconsistent with the track: ignore */
        }
        const float k0 = t->P[0][0] / S, k1 = t->P[1][0] / S;
        t->x[0] += k0 * y;
        t->x[1] += k1 * y;
        const float p00 = t->P[0][0], p01 = t->P[0][1], p11 = t->P[1][1];
        t->P[0][0] = (1.0f - k0) * p00;
        t->P[0][1] = t->P[1][0] = (1.0f - k0) * p01;
        t->P[1][1] = p11 - k1 * p01;
    }
    /* trend is decided from the state right after a measurement, so it
     * doesn't flicker as the prediction's uncertainty grows between updates */
    t->v_upd = t->x[1];
    t->v_std_upd = sqrtf(t->P[1][1]);
    t->ever_valid = true;
    t->last_valid_ms = t_ms;
}

/* ---- bearing from the strength map ---- */

// finds the tags direction from the strength map smooths it finds the peak and checks the peak is real
// (you swept past it on both sides and it stands out enough) then sets the bearing and confidence
static void find_bearing(loc_track_t *t, uint32_t now_ms, loc_estimate_t *out)
{
    float v[LOC_BINS];
    bool seen[LOC_BINS];
    uint32_t n_seen = 0;
    for (uint32_t b = 0; b < LOC_BINS; b++) {
        decay_bin(t, b, now_ms);
        seen[b] = t->bin_seen[b] && t->bin_sw[b] > 0.05f;   /* forgotten after ~3 tau */
        v[b] = seen[b] ? t->bin_swa[b] / t->bin_sw[b] : 0.0f;
        if (seen[b]) n_seen++;
    }
    if (n_seen < 5u) return;

    /* smooth with neighbours [1/4 1/2 1/4], only over visited bins */
    float s[LOC_BINS];
    for (uint32_t b = 0; b < LOC_BINS; b++) {
        if (!seen[b]) { s[b] = 0.0f; continue; }
        const uint32_t l = (b + LOC_BINS - 1u) % LOC_BINS, r = (b + 1u) % LOC_BINS;
        float acc = 0.5f * v[b], w = 0.5f;
        if (seen[l]) { acc += 0.25f * v[l]; w += 0.25f; }
        if (seen[r]) { acc += 0.25f * v[r]; w += 0.25f; }
        s[b] = acc / w;
    }

    uint32_t p = 0;
    for (uint32_t b = 1; b < LOC_BINS; b++) {
        if (s[b] > s[p]) p = b;
    }
    /* the peak must be surrounded: visited, lower bins on both sides */
    bool left = false, right = false;
    for (uint32_t k = 1; k <= 3u; k++) {
        const uint32_t l = (p + LOC_BINS - k) % LOC_BINS, r = (p + k) % LOC_BINS;
        if (seen[l] && s[l] < s[p]) left = true;
        if (seen[r] && s[r] < s[p]) right = true;
    }
    if (!left || !right) return;

    /* contrast: peak vs. the median visited bin */
    float sorted[LOC_BINS];
    uint32_t m = 0;
    for (uint32_t b = 0; b < LOC_BINS; b++) if (seen[b]) sorted[m++] = s[b];
    for (uint32_t i = 1; i < m; i++) {
        const float key = sorted[i];
        uint32_t j = i;
        while (j > 0u && sorted[j - 1u] > key) { sorted[j] = sorted[j - 1u]; j--; }
        sorted[j] = key;
    }
    const float typical = sorted[m / 2u];
    const float contrast = (typical > 0.0f) ? s[p] / typical : 0.0f;
    if (contrast < t->cfg.min_contrast) return;

    /* refine between bins with a parabola through the peak and its neighbours */
    const uint32_t l = (p + LOC_BINS - 1u) % LOC_BINS, r = (p + 1u) % LOC_BINS;
    float delta = 0.0f;
    if (seen[l] && seen[r]) {
        const float den = s[l] - 2.0f * s[p] + s[r];
        if (den < 0.0f) {
            delta = 0.5f * (s[l] - s[r]) / den;
            delta = fmaxf(-0.5f, fminf(0.5f, delta));
        }
    }
    out->bearing_valid = true;
    out->bearing_deg = wrap360(((float)p + delta) * BIN_DEG);
    /* confidence: grows with contrast (1.3 -> 50%, 1.6+ -> 100%) and coverage.
     * PLACEHOLDER scale: retune once the real antenna pattern is measured. */
    const float c_contrast = fminf(1.0f, (contrast - 1.0f) / 0.6f);
    const float c_cover = fminf(1.0f, (float)n_seen / 12.0f);   /* ~120 deg swept */
    out->confidence_pct = 100.0f * c_contrast * c_cover;
}

// gives the latest answer bearing distance warmer or colder and status (searching tracking found or lost)
void loc_estimate(loc_track_t *t, uint32_t t_ms, loc_estimate_t *out)
{
    memset(out, 0, sizeof *out);
    find_bearing(t, t_ms, out);

    if (t->kf_init) {
        kf_predict(t, t_ms);
        out->range_valid = true;
        out->range_m = t->x[0];
        out->range_std_m = sqrtf(t->P[0][0]);
        out->speed_mps = t->v_upd;
        if (t->v_std_upd > 3.0f * t->cfg.trend_speed_mps) out->trend = LOC_TREND_NONE;   /* speed not known yet */
        else if (t->v_upd < -t->cfg.trend_speed_mps) out->trend = LOC_TREND_WARMER;
        else if (t->v_upd > t->cfg.trend_speed_mps) out->trend = LOC_TREND_COLDER;
        else out->trend = LOC_TREND_STEADY;
    }

    if (t->ever_valid && t_ms - t->last_valid_ms > t->cfg.lost_timeout_ms) {
        out->status = LOC_LOST;
    } else if (out->range_valid && out->range_m < t->cfg.found_range_m) {
        out->status = LOC_FOUND;
    } else if (out->bearing_valid || out->range_valid) {
        out->status = LOC_TRACKING;
    } else {
        out->status = LOC_SEARCHING;
    }
}
