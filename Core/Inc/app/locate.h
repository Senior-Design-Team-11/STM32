#ifndef LOCATE_H
#define LOCATE_H

/*
 * Live direction finding ("which way is the tag?").
 *
 * While the amplifier is on, every LOCATE_PERIOD_MS:
 *   1. read the IMU heading,
 *   2. measure the tag's strength on LOCATE_NUM_CH channels spread over the band
 *      (short blocks, DSP Stages 4-6 on the MCU),
 *   3. feed the combined strength + heading to loc_track (Stage 8), which keeps a
 *      strength-vs-heading map and reports the heading where it peaks,
 *   4. update the Finding screen arrow, and log the reading into g_ctrlf_capture
 *      (format below) so the laptop can dump and plot it.
 *
 * Why several channels: the strength at one frequency rises and falls with the
 * reflection's phase (badly so while the I channel is dead and only Q sees the tag:
 * Q = A*cos(phase)). The phase is different on each channel, so the RMS over channels
 * spread across the band tracks the true strength A.
 *
 * The user sweeps the scanner slowly left and right past the tag; the bearing appears
 * once both sides of the peak have been seen (loc_track's contrast test).
 *
 * Log format in g_ctrlf_capture (little-endian):
 *   locate_log_hdr_t, then `count` locate_log_entry_t.
 */

#include <stdbool.h>
#include <stdint.h>

#define LOCATE_NUM_CH       4u
#define LOCATE_PERIOD_MS    50u      /* 20 readings/s: follows the phase through a hand swing */

#define LOCATE_LOG_MAGIC    "CTRLFLOC"
#define LOCATE_LOG_VERSION  2u

typedef struct __attribute__((packed)) {
    char     magic[8];          /* "CTRLFLOC" */
    uint16_t version;
    uint16_t entry_bytes;       /* sizeof(locate_log_entry_t) */
    uint32_t count;             /* entries written */
    uint32_t tone_mhz;          /* detected tag tone, milli-Hz (0 = not found yet) */
    uint32_t ch_hz[LOCATE_NUM_CH];
} locate_log_hdr_t;             /* 36 bytes */

#define LOCATE_F_HEADING_OK  (1u << 0)
#define LOCATE_F_TONE_OK     (1u << 1)
#define LOCATE_F_BEARING_OK  (1u << 2)

typedef struct __attribute__((packed)) {
    uint32_t t_ms;
    uint16_t heading_cdeg;      /* IMU heading, 0.01 deg, 0..35999 */
    uint16_t bearing_cdeg;      /* loc_track bearing, 0.01 deg (valid if LOCATE_F_BEARING_OK) */
    uint8_t  flags;             /* LOCATE_F_* */
    uint8_t  confidence_pct;
    uint16_t late;              /* ADC samples that overran their slot */
    float    amp_v[LOCATE_NUM_CH];   /* tag strength per channel, volts at the ADC */
    float    snr[LOCATE_NUM_CH];     /* linear */
    float    phase_rad[LOCATE_NUM_CH]; /* tag I/Q step direction (+-pi/2 only while I is dead) */
} locate_log_entry_t;           /* 60 bytes */

typedef enum {
    LOCATE_OFF = 0,
    LOCATE_SEARCHING,           /* running, tag tone not found yet */
    LOCATE_TRACKING,            /* tone found, no bearing yet (sweep past the tag) */
    LOCATE_BEARING,             /* bearing valid */
} locate_state_t;

/* Start: PLL locked and amplifier on are required (checked by the caller).
 * fixed_hz = 0: the normal 4 channels spread over the band.
 * fixed_hz != 0: measure only at that frequency (for debugging the receiver, e.g. the
 * I channel: with only Q working the phase reads +-90 deg and the strength fades). */
bool Locate_Start(uint32_t fixed_hz);
void Locate_Stop(void);         /* also returns the PLL to the frequency it started on */
bool Locate_IsActive(void);

/* Call every main-loop pass; does nothing unless active and the period elapsed.
 * Stops by itself if the amplifier turns off (safety timer, loss of lock). */
void Locate_Poll(void);

locate_state_t Locate_State(void);
uint32_t Locate_Count(void);
int32_t  Locate_HeadingCdeg(void);      /* last heading */
int32_t  Locate_BearingCdeg(void);      /* -1 if none */
uint32_t Locate_StrengthUv(void);       /* last combined strength, microvolts */
int32_t  Locate_PhaseDeg(void);         /* phase on the strongest channel of the last reading,
                                           degrees; +-90 only = only Q sees the tag */

#endif
