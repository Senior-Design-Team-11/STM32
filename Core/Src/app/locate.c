#include "locate.h"
#include "ad7380.h"
#include "bno055.h"
#include "capture_ram.h"
#include "scanner_hw.h"
#include "ctrlf_params.h"
#include "dsp_detect.h"
#include "dsp_frontend.h"
#include "dsp_measure.h"
#include "lmx2571.h"
#include "loc_track.h"
#include "pe43711.h"
#include "rf_tx.h"
#include "scanner.h"
#include "main.h"
#include <math.h>
#include <string.h>

_Static_assert(sizeof(locate_log_hdr_t) == 36, "log header layout (tools read it)");
_Static_assert(sizeof(locate_log_entry_t) == 60, "log entry layout (tools read it)");

/* Same block as the ranging sweep: ~7 tone cycles, enough to detect the tone. */
#define LOCATE_PAIRS      1628u
#define LOCATE_SETTLE_MS  2u

/* Channels spread over the band (indices into the 50-channel plan). */
static const uint8_t k_ch[LOCATE_NUM_CH] = {3u, 17u, 31u, 45u};

static bool           s_active;
static locate_state_t s_state;
static uint32_t       s_last_ms;
static uint32_t       s_home_hz;
static bool           s_tone_found;
static float          s_tone_hz;
static uint32_t       s_count;
static int32_t        s_heading_cdeg;
static int32_t        s_bearing_cdeg = -1;
static uint32_t       s_strength_uv;
static int32_t        s_phase_deg;
static uint32_t       s_fixed_hz;       /* 0 = spread channels */

static int16_t     s_iq[2u * LOCATE_PAIRS];
static dsp_fe_t    s_fe;
static dsp_dwell_t s_dw;
static loc_track_t s_trk;

// the locate log lives at the very start of the capture ram buffer so this just hands back a pointer to its header
static locate_log_hdr_t *hdr(void)
{
    return (locate_log_hdr_t *)(void *)g_ctrlf_capture;
}

// gives the frequency for channel slot k either the fixed one if you picked one or one of the 4 channels spread across the band
static uint32_t ch_hz(uint32_t k)
{
    return s_fixed_hz ? s_fixed_hz : CTRLF_CH0_HZ + (uint32_t)k_ch[k] * CTRLF_CH_SPACING_HZ;
}

// jumps the pll to a new frequency but cranks the attenuator to max first so we dont blast junk while it relocks then puts it back
static HAL_StatusTypeDef retune(uint32_t rf_hz)
{
    const uint8_t atten = Pe43711_Qdb();
    (void)Pe43711_SetQdb(PE43711_MAX_QDB);
    const HAL_StatusTypeDef st = Lmx2571_SetFrequency(rf_hz);
    (void)Pe43711_SetQdb(atten);
    return st;
}

// kicks off live direction finding sets up the adc dsp and tracker and writes a fresh log header for the laptop tools
// pass 0 to hop across the band or a frequency to just sit on one channel
bool Locate_Start(uint32_t fixed_hz)
{
    if (s_active) {
        Locate_Stop();
    }
    s_fixed_hz = fixed_hz;
    if (Ad7380_Init() != HAL_OK) {
        return false;
    }
    s_home_hz = Lmx2571_FrequencyHz();
    dsp_fe_init(&s_fe, (float)SCANNER_HW_ADC_RATE_HZ);
    loc_cfg_t cfg;
    loc_default_cfg(&cfg);
    loc_init(&s_trk, &cfg);

    locate_log_hdr_t *h = hdr();
    memset(h, 0, sizeof *h);
    memcpy(h->magic, LOCATE_LOG_MAGIC, 8);
    h->version = LOCATE_LOG_VERSION;
    h->entry_bytes = (uint16_t)sizeof(locate_log_entry_t);
    for (uint32_t k = 0; k < LOCATE_NUM_CH; k++) {
        h->ch_hz[k] = ch_hz(k);
    }

    s_tone_found = false;
    s_tone_hz = 0.0f;
    s_count = 0;
    s_bearing_cdeg = -1;
    s_strength_uv = 0;
    s_phase_deg = 0;
    s_last_ms = HAL_GetTick() - LOCATE_PERIOD_MS;
    s_state = LOCATE_SEARCHING;
    s_active = true;
    return true;
}

// turns locating off and puts the pll back on whatever frequency it was on before we started hopping around
void Locate_Stop(void)
{
    if (!s_active) {
        return;
    }
    s_active = false;
    s_state = LOCATE_OFF;
    if (Lmx2571_IsPowered() && s_home_hz != 0u) {
        (void)retune(s_home_hz);
    }
}

// just tells you if locating is running rn (pointfinder checks this so it stays off the arrow)
bool Locate_IsActive(void)
{
    return s_active;
}

// tunes to one channel grabs a chunk of iq samples and runs it through the dsp to get the tags amplitude snr and phase
// the fft tone search only runs until the tone is found once after that it just measures at that freq
static bool measure_channel(uint32_t k, float *amp_v, float *snr, float *phase, uint32_t *late)
{
    *amp_v = 0.0f;
    *snr = 0.0f;
    *phase = 0.0f;
    if (retune(ch_hz(k)) != HAL_OK) {
        return false;
    }
    HAL_Delay(LOCATE_SETTLE_MS);
    *late += Ad7380_Capture(s_iq, LOCATE_PAIRS, SCANNER_HW_ADC_RATE_HZ);

    dsp_fe_reset_settled(&s_fe);
    dsp_dwell_clear(&s_dw, (float)SCANNER_HW_ADC_RATE_HZ / (float)DSP_FE_DECIM);
    if (dsp_fe_process(&s_fe, s_iq, LOCATE_PAIRS, false, &s_dw) != DSP_FE_OK) {
        return false;
    }
    if (!s_tone_found) {
        dsp_detect_cfg_t dcfg;
        dsp_detect_default_cfg(&dcfg);
        dsp_tone_t tone;
        if (!dsp_detect_tone(&dcfg, &s_dw, &tone) || !tone.present) {
            return false;
        }
        s_tone_found = true;
        s_tone_hz = tone.freq_hz;
        hdr()->tone_mhz = (uint32_t)(tone.freq_hz * 1000.0f);
    }
    dsp_meas_cfg_t mcfg;
    dsp_measure_default_cfg(&mcfg);
    dsp_meas_t m;
    if (!dsp_measure(&mcfg, &s_dw, s_tone_hz, &m)) {
        return false;
    }
    *amp_v = m.amp_v;
    *snr = m.snr;
    *phase = m.phase_rad;
    return true;
}

// the main locate step runs every 50ms reads the compass measures all 4 channels and feeds strength + heading into the tracker
// then updates the arrow on the finding screen and saves a log entry
void Locate_Poll(void)
{
    if (!s_active) {
        return;
    }
    if (!RfTx_IsOn() || !Lmx2571_IsPowered()) {
        Locate_Stop();                  /* safety timer or lock loss turned the TX off */
        return;
    }
    const uint32_t now = HAL_GetTick();
    if (now - s_last_ms < LOCATE_PERIOD_MS) {
        return;
    }
    s_last_ms = now;

    locate_log_entry_t e;
    memset(&e, 0, sizeof e);
    e.t_ms = now;

    BNO055_Euler eul;
    const bool heading_ok = (BNO055_GetEuler(&eul) == HAL_OK) && isfinite(eul.heading);
    if (heading_ok) {
        e.flags |= LOCATE_F_HEADING_OK;
        e.heading_cdeg = (uint16_t)(lroundf(eul.heading * 100.0f) % 36000);
        s_heading_cdeg = e.heading_cdeg;
    }

    /* strength: RMS over the channels (see locate.h), SNR: mean */
    uint32_t late = 0;
    float sum_a2 = 0.0f, sum_snr = 0.0f, best_a = -1.0f, best_ph = 0.0f;
    uint32_t n_ok = 0;
    for (uint32_t k = 0; k < LOCATE_NUM_CH; k++) {
        float a, s, ph;                  /* locals: e is packed */
        if (measure_channel(k, &a, &s, &ph, &late)) {
            n_ok++;
        }
        e.amp_v[k] = a;
        e.snr[k] = s;
        e.phase_rad[k] = ph;
        if (a > best_a) {
            best_a = a;
            best_ph = ph;
        }
        sum_a2 += a * a;
        sum_snr += s;
    }
    e.late = (uint16_t)(late > 0xFFFFu ? 0xFFFFu : late);

    if (s_tone_found && n_ok > 0u) {
        e.flags |= LOCATE_F_TONE_OK;
        const float amp = sqrtf(sum_a2 / (float)LOCATE_NUM_CH);
        const float snr = sum_snr / (float)LOCATE_NUM_CH;
        s_strength_uv = (uint32_t)(amp * 1e6f);
        s_phase_deg = (int32_t)lroundf(best_ph * 57.29578f);
        if (heading_ok) {
            loc_add_strength(&s_trk, now, eul.heading, amp, snr);
        }
    }

    loc_estimate_t est;
    loc_estimate(&s_trk, now, &est);
    e.confidence_pct = (uint8_t)fminf(fmaxf(est.confidence_pct, 0.0f), 100.0f);
    if (est.bearing_valid) {
        e.flags |= LOCATE_F_BEARING_OK;
        e.bearing_cdeg = (uint16_t)(lroundf(est.bearing_deg * 100.0f) % 36000);
        s_bearing_cdeg = e.bearing_cdeg;
        s_state = LOCATE_BEARING;
    } else {
        s_state = s_tone_found ? LOCATE_TRACKING : LOCATE_SEARCHING;
    }

    /* Finding screen: arrow only once there is a bearing; signal bar = SNR in dB */
    if (heading_ok && est.bearing_valid) {
        const float arrow = loc_arrow_deg(est.bearing_deg, eul.heading);
        const float snr_db = (e.flags & LOCATE_F_TONE_OK) && sum_snr > 0.0f
                             ? 10.0f * log10f(sum_snr / (float)LOCATE_NUM_CH) : 0.0f;
        Scanner_SetFindingInfo((int16_t)lroundf(arrow) % 360, 0u,
                               (uint8_t)fminf(fmaxf(snr_db * 2.0f, 0.0f), 100.0f));
    }

    /* log (stops quietly when the buffer is full; tracking continues) */
    const uint32_t off = sizeof(locate_log_hdr_t) + s_count * sizeof(locate_log_entry_t);
    if (off + sizeof e <= CAPTURE_RAM_BYTES) {
        memcpy(&g_ctrlf_capture[off], &e, sizeof e);
        s_count++;
        hdr()->count = s_count;
    }
}

// little getters so the screens and laptop tools can read the latest locate results
locate_state_t Locate_State(void)  { return s_state; }
uint32_t Locate_Count(void)        { return s_count; }
int32_t  Locate_HeadingCdeg(void)  { return s_heading_cdeg; }
int32_t  Locate_BearingCdeg(void)  { return s_bearing_cdeg; }
uint32_t Locate_StrengthUv(void)   { return s_strength_uv; }
int32_t  Locate_PhaseDeg(void)     { return s_phase_deg; }
