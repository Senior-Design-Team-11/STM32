#include "adc_stream.h"
#include "rf_test.h"
#include "scanner_diag.h"
#include "ad7380.h"
#include "capture_ram.h"
#include "ctrlf_params.h"
#include "lmx2571.h"
#include "locate.h"
#include "pe43711.h"
#include "rf_bus.h"
#include "rf_tx.h"
#include "scanner_hw.h"
#include "main.h"

_Static_assert(sizeof(RfTest_Mailbox) == 96, "tools/rftest.sh depends on this layout");

/* `used` keeps it in the .elf even though only the laptop reads some fields. */
RfTest_Mailbox g_rftest __attribute__((section(".bss.g_rftest"), aligned(32), used));

#define FWD_DET_PERIOD_MS  100u
#define DEFAULT_KHZ        915000u

/* One block = one hop dwell: 10 ms at 500 kS/s = 5000 I/Q pairs (20 KB).
 * 6 blocks fit in the 128 KB capture buffer. */
#define CAPTURE_PAIRS       (CTRLF_ADC_RATE_HZ / 1000u * CTRLF_HOP_DWELL_MS)
#define CAPTURE_MAX_BLOCKS  6u
#define CAPTURE_DEFAULT     4u

_Static_assert(CAPTURE_PAIRS<=RF_SCRATCH_PAIRS, "RF scratch too small");

static uint32_t s_last_fwd_tick;

/* SWD reads/writes RAM directly, not through the CPU's data cache (off today; see capture_ram.c). */
static void cache_invalidate(void)
{
    if (SCB->CCR & SCB_CCR_DC_Msk) {
        SCB_InvalidateDCache_by_Addr((uint32_t *)(void *)&g_rftest, (int32_t)sizeof g_rftest);
    }
}

static void cache_clean(void)
{
    if (SCB->CCR & SCB_CCR_DC_Msk) {
        SCB_CleanDCache_by_Addr((uint32_t *)(void *)&g_rftest, (int32_t)sizeof g_rftest);
    }
}

static int32_t pll_result(HAL_StatusTypeDef st)
{
    return st == HAL_OK ? RFTEST_OK : (st == HAL_TIMEOUT ? RFTEST_ERR_PLL_TIMEOUT : RFTEST_ERR_BUS);
}

static int32_t tx_result(RfTx_Result r)
{
    return r == RF_TX_OK ? RFTEST_OK : (r == RF_TX_ERR_NOT_LOCKED ? RFTEST_ERR_NOT_LOCKED : RFTEST_ERR_BUS);
}

/* Capture `blocks` back-to-back 10 ms blocks at the current frequency into g_ctrlf_capture.
 * Works with the PLL/amplifier on or off (off = noise floor and DC offsets). */
static int32_t capture(uint32_t blocks)
{
    if (blocks > CAPTURE_MAX_BLOCKS) {
        return RFTEST_ERR_BAD_ARG;
    }
    /* Re-initialise every time: if the RF board was power-cycled the ADC lost its setup. */
    const HAL_StatusTypeDef st = Ad7380_Init();
    g_rftest.adc_readback = Ad7380_LastReadback();
    if (st != HAL_OK) {
        return RFTEST_ERR_ADC;
    }

    g_rftest.adc_late = 0;
    g_rftest.capture_records = 0;
    CaptureRam_Begin();
    for (uint32_t k = 0; k < blocks; k++) {
        const uint16_t fwd = RfTx_ReadFwdDetRaw();
        const uint32_t t_us = HAL_GetTick() * 1000u;
        g_rftest.adc_late += Ad7380_Capture(rf_scratch, CAPTURE_PAIRS, SCANNER_HW_ADC_RATE_HZ);

        capture_rec_t rec = {
            .time_us = t_us,
            .rf_hz = Lmx2571_FrequencyHz(),
            .n_pairs = (uint16_t)CAPTURE_PAIRS,
            .flags = (uint16_t)((k == 0 ? (CAPTURE_REC_HOP_START | CAPTURE_REC_SWEEP_START) : 0u)
                                | (ScannerHW_PllLocked() ? 0u : CAPTURE_REC_PLL_UNLOCK)),
            .tx_atten_qdb = Pe43711_Qdb(),
            .fwd_det_raw = fwd,
            .heading_cdeg = 0,
        };
        if (!CaptureRam_Add(&rec, rf_scratch)) {
            CaptureRam_Finish();
            return RFTEST_ERR_CAPTURE_FULL;
        }
        g_rftest.capture_records++;
    }
    CaptureRam_Finish();
    g_rftest.capture_bytes = CaptureRam_BytesUsed();
    g_rftest.adc_ns_per_sample = Ad7380_LastNsPerSample();
    return RFTEST_OK;
}

/* Ranging sweep: hop across `n_hops` channels spread evenly from `first` to `last`,
 * recording one short block per channel. Each block is flagged HOP_START and the first
 * SWEEP_START, so tools/replay.c measures phase per channel and estimates range.
 *
 * Channel choice: the phase-vs-frequency fit repeats every 1 / (greatest common step), so
 * the steps must have 0.5 MHz as their common divisor (-> 2 us unambiguous, more than the
 * scanner's own ~1.3 us delay). Spreading 20 hops over all 50 channels gives a mix of
 * 1 and 1.5 MHz steps (common divisor 0.5 MHz) and the full 24.5 MHz span. A uniform
 * 1.5 MHz step would alias (repeat every 667 ns).
 * 20 hops leaves 1628 samples (3.3 ms, ~7 tone cycles) per channel. The tone detector
 * needs about that: at 24 hops (1356 samples) it misses the tone (checked with
 * ctrlf_simcap), so more hops than fit SWEEP_MIN_PAIRS are refused.
 *
 * The block length is chosen so the whole sweep fills the capture buffer.
 * While the PLL retunes, the attenuator goes to maximum (so the relock transient is not
 * transmitted at power), then back to its previous setting. Ends on the original channel. */
#define SWEEP_DEFAULT_HOPS    20u
#define SWEEP_SETTLE_MS       2u      /* after PLL_LOCK, before sampling */
#define SWEEP_MIN_PAIRS       1600u   /* tone detection needs ~7 cycles (see above) */

static int32_t sweep(uint32_t arg)
{
    const uint32_t n_hops = (arg & 0xFFu) ? (arg & 0xFFu) : SWEEP_DEFAULT_HOPS;
    const uint32_t first  = (arg >> 8) & 0xFFu;
    const uint32_t last   = ((arg >> 16) & 0xFFu) ? ((arg >> 16) & 0xFFu) : (CTRLF_NUM_CHANNELS - 1u);
    if (n_hops < 2u || last >= CTRLF_NUM_CHANNELS || last <= first || n_hops > last - first + 1u) {
        return RFTEST_ERR_BAD_ARG;
    }
    if (!Lmx2571_IsPowered() || Lmx2571_FrequencyHz() == 0u) {
        return RFTEST_ERR_PLL_OFF;
    }

    /* Largest block (multiple of the decimation factor) such that n_hops records fit. */
    uint32_t pairs = CAPTURE_PAIRS;
    while (pairs > SWEEP_MIN_PAIRS &&
           CAPTURE_HDR_BYTES + n_hops * capture_record_bytes(pairs) > CAPTURE_RAM_BYTES) {
        pairs -= CTRLF_DECIM_FACTOR;
    }
    if (CAPTURE_HDR_BYTES + n_hops * capture_record_bytes(pairs) > CAPTURE_RAM_BYTES) {
        return RFTEST_ERR_BAD_ARG;    /* too many hops for the buffer */
    }

    const HAL_StatusTypeDef st = Ad7380_Init();
    g_rftest.adc_readback = Ad7380_LastReadback();
    if (st != HAL_OK) {
        return RFTEST_ERR_ADC;
    }

    const uint32_t home_hz = Lmx2571_FrequencyHz();
    const uint8_t atten = Pe43711_Qdb();
    const bool tx = RfTx_IsOn();
    int32_t result = RFTEST_OK;

    g_rftest.adc_late = 0;
    g_rftest.capture_records = 0;
    CaptureRam_Begin();
    for (uint32_t h = 0; h < n_hops; h++) {
        const uint32_t ch = first + (h * (last - first) + (n_hops - 1u) / 2u) / (n_hops - 1u);
        const uint32_t rf_hz = CTRLF_CH0_HZ + ch * CTRLF_CH_SPACING_HZ;
        if (tx) {
            (void)Pe43711_SetQdb(PE43711_MAX_QDB);
        }
        const HAL_StatusTypeDef pst = Lmx2571_SetFrequency(rf_hz);
        if (tx) {
            (void)Pe43711_SetQdb(atten);
        }
        if (pst != HAL_OK) {
            result = pll_result(pst);
            break;
        }
        HAL_Delay(SWEEP_SETTLE_MS);

        const uint16_t fwd = RfTx_ReadFwdDetRaw();
        const uint32_t t_us = HAL_GetTick() * 1000u;
        g_rftest.adc_late += Ad7380_Capture(rf_scratch, pairs, SCANNER_HW_ADC_RATE_HZ);
        capture_rec_t rec = {
            .time_us = t_us,
            .rf_hz = rf_hz,
            .n_pairs = (uint16_t)pairs,
            .flags = (uint16_t)(CAPTURE_REC_HOP_START | CAPTURE_REC_SETTLED
                                | (h == 0 ? CAPTURE_REC_SWEEP_START : 0u)
                                | (ScannerHW_PllLocked() ? 0u : CAPTURE_REC_PLL_UNLOCK)),
            .tx_atten_qdb = Pe43711_Qdb(),
            .fwd_det_raw = fwd,
            .heading_cdeg = 0,
        };
        if (!CaptureRam_Add(&rec, rf_scratch)) {
            result = RFTEST_ERR_CAPTURE_FULL;
            break;
        }
        g_rftest.capture_records++;
    }
    CaptureRam_Finish();
    g_rftest.capture_bytes = CaptureRam_BytesUsed();
    g_rftest.adc_ns_per_sample = Ad7380_LastNsPerSample();

    /* back to where we started */
    if (tx) {
        (void)Pe43711_SetQdb(PE43711_MAX_QDB);
    }
    const HAL_StatusTypeDef hst = Lmx2571_SetFrequency(home_hz);
    if (tx) {
        (void)Pe43711_SetQdb(atten);
    }
    if (result == RFTEST_OK && hst != HAL_OK) {
        result = pll_result(hst);
    }
    return result;
}

static int32_t run(uint32_t cmd, uint32_t arg)
{
    /* Anything that retunes, switches the RF, or reuses the capture buffer ends a
     * locate session first (status and atten changes may run alongside it). */
    if (cmd != RFTEST_CMD_ATTEN && cmd != RFTEST_CMD_LOCATE_START) {
        Locate_Stop();
    }
    switch (cmd) {
    case RFTEST_CMD_PLL_ON: {
        const uint32_t khz = arg ? arg : DEFAULT_KHZ;
        RfTx_Off();                                  /* never retune with the amplifier on */
        return pll_result(Lmx2571_PowerUp(khz * 1000u));
    }
    case RFTEST_CMD_FREQ:
        if (!Lmx2571_IsPowered()) {
            return RFTEST_ERR_PLL_OFF;
        }
        return pll_result(Lmx2571_SetFrequency(arg * 1000u));
    case RFTEST_CMD_PLL_OFF:
    case RFTEST_CMD_ALL_OFF:
        RfTx_Off();
        Lmx2571_PowerDown();
        return RFTEST_OK;
    case RFTEST_CMD_TX_ON:
        if (arg > PE43711_MAX_QDB) {
            return RFTEST_ERR_BAD_ARG;
        }
        g_rftest.state &= ~RFTEST_ST_TX_TIMED_OUT;
        return tx_result(RfTx_On((uint8_t)arg));
    case RFTEST_CMD_TX_OFF:
        RfTx_Off();
        return RFTEST_OK;
    case RFTEST_CMD_ATTEN:
        if (arg > PE43711_MAX_QDB) {
            return RFTEST_ERR_BAD_ARG;
        }
        return tx_result(RfTx_SetAtten((uint8_t)arg));
    case RFTEST_CMD_CAPTURE:
        return capture(arg ? arg : CAPTURE_DEFAULT);
    case RFTEST_CMD_SWEEP:
        return sweep(arg);
    case RFTEST_CMD_LOCATE_START:
        if (!Lmx2571_IsPowered() || Lmx2571_FrequencyHz() == 0u) {
            return RFTEST_ERR_PLL_OFF;
        }
        if (!RfTx_IsOn()) {
            return RFTEST_ERR_TX_OFF;
        }
        if (arg != 0u && (arg < 902000u || arg > 928000u)) {
            return RFTEST_ERR_BAD_ARG;
        }
        return Locate_Start(arg * 1000u) ? RFTEST_OK : RFTEST_ERR_ADC;
    case RFTEST_CMD_LOCATE_STOP:
        return RFTEST_OK;                    /* stopped above */
    default:
        return RFTEST_ERR_UNKNOWN_CMD;
    }
}

static void update_status(void)
{
    uint32_t st = g_rftest.state & RFTEST_ST_TX_TIMED_OUT;
    if (Lmx2571_IsPowered()) {
        st |= RFTEST_ST_PLL_POWERED;
    }
    if (Lmx2571_IsPowered() && ScannerHW_PllLocked()) {
        st |= RFTEST_ST_PLL_LOCKED;
    }
    if (RfTx_IsOn()) {
        st |= RFTEST_ST_PA_ON;
    }
    g_rftest.state = st;
    g_rftest.rf_khz = (st & RFTEST_ST_PLL_LOCKED) ? Lmx2571_FrequencyHz() / 1000u : 0u;
    g_rftest.atten_qdb = Pe43711_Qdb();
    g_rftest.tx_ms_left = RfTx_MsLeft();
    /* low byte: locate_state_t; bits 16..31: phase in degrees (signed), see rf_test.h */
    g_rftest.locate_state = (uint32_t)Locate_State()
                            | ((uint32_t)(uint16_t)(int16_t)Locate_PhaseDeg() << 16);
    g_rftest.locate_count = Locate_Count();
    g_rftest.locate_heading_cdeg = Locate_HeadingCdeg();
    g_rftest.locate_bearing_cdeg = Locate_BearingCdeg();
    g_rftest.locate_strength_uv = Locate_StrengthUv();
}

void RfTest_Init(void)
{
    g_rftest = (RfTest_Mailbox){
        .magic = RFTEST_MAGIC,
        .version = RFTEST_VERSION,
        .min_atten_qdb = RF_TX_MIN_ATTEN_QDB,
        .atten_qdb = PE43711_MAX_QDB,
    };
    RfBus_Init();
    cache_clean();
}

void RfTest_Poll(void)
{
    cache_invalidate();

    const bool target = Scanner_TargetActive();
    const bool dev = Scanner_InDeveloperMenu() || target;
    if (!dev && RfTx_Poll()) {
        g_rftest.state |= RFTEST_ST_TX_TIMED_OUT;
    }

    const uint32_t cmd = g_rftest.cmd;
    if (cmd != RFTEST_CMD_NONE) {
        const uint32_t arg = g_rftest.arg;
        if (!dev) {
            g_rftest.result = run(cmd, arg);
        } else if (cmd == RFTEST_CMD_ALL_OFF || cmd == RFTEST_CMD_TX_OFF || cmd == RFTEST_CMD_PLL_OFF) {
            if (target) Target_Stop(); else Bench_Stop();
            g_rftest.result = RFTEST_OK;
        } else {
            g_rftest.result = RFTEST_ERR_DEV_ACTIVE;
        }
        g_rftest.last_cmd = cmd;
        g_rftest.cmd_count++;
        g_rftest.cmd = RFTEST_CMD_NONE;       /* tells the laptop we're done */
    }

    Locate_Poll();

    const uint32_t now = HAL_GetTick();
    if (now - s_last_fwd_tick >= FWD_DET_PERIOD_MS) {
        s_last_fwd_tick = now;
        g_rftest.fwd_det_raw = RfTx_ReadFwdDetRaw();
    }

    update_status();
    g_rftest.heartbeat++;
    cache_clean();
}
