#ifndef CTRLF_PARAMS_H
#define CTRLF_PARAMS_H

//PLACEHOLDERS THIS IS FAKE DATA CHANGE 

/* ---- Receiver ADC (AD7380) --------------------------------------------- */
/* Playground uses 1 MS/s, but the scanner PCB reads both channels over one
 * SPI line (~27 MHz max), which caps the rate around 500-700 kS/s.
 * Design value. The board currently samples at SCANNER_HW_ADC_RATE_HZ (scanner_hw.h, lower:
 * see there); capture files record the real rate, and the DSP takes fs as a parameter. */
#define CTRLF_ADC_RATE_HZ            500000u
#define CTRLF_DECIM_FACTOR           4u                      /* 500 kS/s -> 125 kS/s */
#define CTRLF_IQ_RATE_HZ             (CTRLF_ADC_RATE_HZ / CTRLF_DECIM_FACTOR)  /* 125 kS/s, same as playground */

/* ---- Tag ranging tone ------------------------------------------------- */
/* Real tag: LPTIM on 32.768 kHz, period 15 counts, high 5 counts.
 * (Playground's 5.333 kHz pilot does NOT match the tag.) */
#define CTRLF_PILOT_NOMINAL_HZ       2133.0f                 /* 32768 / 15 */
#define CTRLF_PILOT_DUTY             (1.0f / 3.0f)
/* Tag has no crystal (internal RC clock). Requirement 9.1 allows +/-5%.
 * (Playground's 30-500 ppm are crystal numbers and far too tight.) */
#define CTRLF_TAG_CLOCK_TOL          0.05f
#define CTRLF_PILOT_SEARCH_MIN_HZ    (CTRLF_PILOT_NOMINAL_HZ * (1.0f - CTRLF_TAG_CLOCK_TOL))
#define CTRLF_PILOT_SEARCH_MAX_HZ    (CTRLF_PILOT_NOMINAL_HZ * (1.0f + CTRLF_TAG_CLOCK_TOL))

/* ---- Frame format (both directions) ------------------------------------ */
/* From playground: preamble AAAA, sync D3, Manchester (bit 1 = low-high,
 * bit 0 = high-low), CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF) over the payload. */
#define CTRLF_BIT_RATE_BPS           10000u                  /* 20 k chips/s */
#define CTRLF_PREAMBLE               0xAAAAu
#define CTRLF_PREAMBLE_LEN           2u                      /* bytes */
#define CTRLF_SYNC_BYTE              0xD3u
#define CTRLF_CRC16_POLY             0x1021u
#define CTRLF_CRC16_INIT             0xFFFFu

/* Tag -> scanner ID reply, from playground: payload = 8-byte ID + 1-byte transaction. */
#define CTRLF_TAG_ID_LEN             8u
#define CTRLF_REPLY_PAYLOAD_LEN      (CTRLF_TAG_ID_LEN + 1u)

/* Scanner -> tag command (not in playground): payload = command byte + 8-byte ID. */
typedef enum {
    CTRLF_CMD_IDENTIFY   = 0x01,   /* reply with ID frame */
    CTRLF_CMD_RANGE      = 0x02,   /* start ranging tone */
    CTRLF_CMD_STOP       = 0x03,   /* stop ranging tone */
    CTRLF_CMD_PROGRAM_ID = 0x04    /* set new ID (only accepted while tag button held) */
} ctrlf_cmd_t;
#define CTRLF_CMD_PAYLOAD_LEN        (1u + CTRLF_TAG_ID_LEN)

/* ---- Channel plan ----------------------------------------------------- */
/* FCC 15.247 frequency hopping: >= 50 channels, <= 0.4 s per channel per 20 s.
 * (Playground's 20 channels at 903-927 MHz would not meet this.) */
#define CTRLF_NUM_CHANNELS           50u
#define CTRLF_CH0_HZ                 902750000u
#define CTRLF_CH_SPACING_HZ          500000u                 /* -> 902.75 ... 927.25 MHz */
#define CTRLF_MAX_DWELL_MS           400u                    /* legal limit per channel per window */
#define CTRLF_DWELL_WINDOW_MS        20000u

/* Ranging sweep: per channel, discard the settling time then measure.
 * Playground uses 16 ms settle + 9 ms measure, but its 16 ms comes from an old
 * filter design; the real 1.6 kHz high-pass settles in about 1 ms. */
#define CTRLF_HOP_SETTLE_MS          1u
#define CTRLF_HOP_MEASURE_MS         9u                      /* ~19 cycles of the tone */
#define CTRLF_HOP_DWELL_MS           (CTRLF_HOP_SETTLE_MS + CTRLF_HOP_MEASURE_MS)

/* ---- Timing ----------------------------------------------------------- */
/* Charge time (not modeled in playground: its tag is always powered).
 * Start short, double on each missed reply, give up at the max. */
#define CTRLF_CHARGE_MS_START        100u
#define CTRLF_CHARGE_MS_MAX          1000u

/* How long the tag keeps the ranging tone on per RANGE command before it
 * stops by itself. Playground recordings run ~2.3 s. */
#define CTRLF_RANGE_BURST_MS         2000u

/* Mark the tag lost if no valid measurement for this long (requirement TIDR 6.3). */
#define CTRLF_LOST_TIMEOUT_MS        1000u

/* ---- Receiver analog path (from the RF PCB) ---------------------------- */
/* AC coupling into the THS4552: 100 nF + 1 kOhm, first-order high-pass.
 * The schematic marks it "HP provisional": update if the parts change. */
#define CTRLF_RX_HPF_HZ              1591.5f                 /* 1 / (2*pi*1k*100n) */
#define CTRLF_ADC_FS_V               2.5f                    /* AD7380 +/- full scale (internal ref) */

/* ---- DSP tuning: ALL PLACEHOLDERS, retune from real captures ------------
 * Every value here is a starting guess, picked so the simulator tests pass
 * with margin. The tuning list in tools/README.md says how to set each one
 * from real data. */
#define CTRLF_DSP_CLIP_CODE          32000                   /* |ADC code| >= this counts as clipped */
#define CTRLF_DSP_DETECT_MIN_SNR     10.0f                   /* Stage 5: tone "present" threshold (linear) */
#define CTRLF_DSP_HARM_MIN_FRAC      0.06f                   /* Stage 5: 2nd harmonic SNR >= this * tone SNR */
#define CTRLF_DSP_MEAS_MIN_SNR       3.0f                    /* Stage 6: below this, channel weight = 0 */
#define CTRLF_DSP_MEAS_SNR_CAP       1000.0f                 /* Stage 6: weight never above this */
#define CTRLF_DSP_SIGN_MIN_MARGIN    0.25f                   /* Stage 6: 180 deg choice must be at least this clear */
#define CTRLF_RANGE_CAL_DELAY_S      0.0f                    /* Stage 7: scanner internal delay (bench calibration) */
#define CTRLF_FOUND_RANGE_M          0.5f                    /* Stage 8: closer than this = "found" (requirement 12) */

#endif /* CTRLF_PARAMS_H */
