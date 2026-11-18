#ifndef LOC_TRACK_H
#define LOC_TRACK_H

/*
 * Stage 8: Direction and output. Combines measurements over time into what the
 * Finding screen shows: an arrow, a distance, warmer/colder, and a status.
 *
 * Direction (bearing):
 *   The antennas pick up the tag most strongly when pointed at it. As the user
 *   sweeps the scanner around, each measurement's strength is filed under the
 *   IMU heading it was taken at (a 10 deg-per-bin "strength map", older
 *   readings fading out). The tag's bearing is where the smoothed map peaks.
 *   A bearing is only reported once the peak is real: the user has swept past
 *   it on both sides and it stands out enough (contrast).
 *
 * Distance:
 *   Stage 7 ranges go through a small Kalman filter (distance + speed), so one
 *   bad sweep can't make the number jump; wildly inconsistent ranges are rejected.
 *   The speed gives warmer (getting closer) / colder (moving away).
 *
 * Status: SEARCHING (nothing usable yet) -> TRACKING -> FOUND (close enough),
 *   or LOST if no good measurement arrived for CTRLF_LOST_TIMEOUT_MS (TIDR 6.3).
 *
 * Headings and bearings are compass degrees (0 = north, clockwise, 0..360).
 * The arrow on screen = bearing - current heading (loc_arrow_deg()).
 *
 * Pure C, no HAL. Times are milliseconds from any monotonic clock (HAL_GetTick()).
 */

#include <stdbool.h>
#include <stdint.h>

#include "ranging.h"

#define LOC_BINS  36u     /* 10 deg each */

typedef enum {
    LOC_SEARCHING = 0,
    LOC_TRACKING,
    LOC_FOUND,
    LOC_LOST,
} loc_status_t;

typedef enum {
    LOC_TREND_NONE = 0,   /* not enough range history */
    LOC_TREND_WARMER,     /* getting closer */
    LOC_TREND_COLDER,     /* moving away */
    LOC_TREND_STEADY,
} loc_trend_t;

typedef struct {
    float    strength_tau_s;   /* strength map memory: older readings fade with this time constant */
    float    min_contrast;     /* peak / typical-visited-bin needed to trust a bearing */
    float    min_snr;          /* ignore strength readings below this SNR */
    float    range_accel;      /* Kalman: how fast the distance can change (m/s^2) */
    float    range_gate_sigma; /* reject ranges this many sigma from the prediction */
    float    trend_speed_mps;  /* |speed| above this -> warmer / colder */
    float    found_range_m;    /* closer than this -> FOUND */
    uint32_t lost_timeout_ms;
} loc_cfg_t;

typedef struct {
    loc_status_t status;
    bool         bearing_valid;
    float        bearing_deg;      /* compass bearing to the tag */
    float        confidence_pct;   /* 0..100, for Scanner_SetFindingInfo */
    bool         range_valid;
    float        range_m;          /* filtered distance */
    float        range_std_m;
    float        speed_mps;        /* + = moving away */
    loc_trend_t  trend;
} loc_estimate_t;

typedef struct {
    loc_cfg_t cfg;
    /* strength map: time-decayed weighted average per heading bin */
    float     bin_sw[LOC_BINS], bin_swa[LOC_BINS];
    uint32_t  bin_t_ms[LOC_BINS];
    bool      bin_seen[LOC_BINS];
    /* range Kalman filter: x = [range, speed], P = covariance */
    bool      kf_init;
    float     x[2], P[2][2];
    uint32_t  kf_t_ms;
    uint32_t  n_range_rejected;
    float     v_upd, v_std_upd;     /* speed and its std at the last range update (for the trend) */
    /* liveness */
    bool      ever_valid;
    uint32_t  last_valid_ms;
} loc_track_t;

/* Defaults; FOUND distance and timeouts from ctrlf_params.h. */
void loc_default_cfg(loc_cfg_t *cfg);
void loc_init(loc_track_t *t, const loc_cfg_t *cfg);

/* One strength reading (e.g. Stage 6 amp_v, or the average over a sweep),
 * taken while the scanner pointed at heading_deg. */
void loc_add_strength(loc_track_t *t, uint32_t t_ms, float heading_deg, float amp, float snr);

/* One Stage 7 result. Invalid results are ignored. */
void loc_add_range(loc_track_t *t, uint32_t t_ms, const ranging_result_t *r);

/* Current best estimate. */
void loc_estimate(loc_track_t *t, uint32_t t_ms, loc_estimate_t *out);

/* Arrow angle on screen (0 = straight ahead, clockwise, 0..360). */
float loc_arrow_deg(float bearing_deg, float heading_now_deg);

#endif /* LOC_TRACK_H */
