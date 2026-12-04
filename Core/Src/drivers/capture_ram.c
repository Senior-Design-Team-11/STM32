#include "capture_ram.h"
#include "scanner_hw.h"
#include "ctrlf_params.h"
#include "main.h"     /* CMSIS core: SCB cache functions */

/* 32-byte aligned so cache maintenance by address covers it exactly. */
uint8_t g_ctrlf_capture[CAPTURE_RAM_BYTES] __attribute__((section(".bss.g_ctrlf_capture"), aligned(32)));

static capture_writer_t s_w;

/*
 * SWD reads RAM directly, not through the CPU's data cache. If the D-cache is
 * on, recent writes may still be sitting in the cache, so push them out.
 * (D-cache is currently off in main.c; this keeps it working once it's on.)
 */
// makes sure our writes actually landed in ram so the laptop reads the right thing
static void flush_to_ram(void)
{
    if (SCB->CCR & SCB_CCR_DC_Msk) {
        SCB_CleanDCache_by_Addr((uint32_t *)(void *)g_ctrlf_capture, (int32_t)CAPTURE_RAM_BYTES);
    }
}

// starts a new capture writes a fresh file header at the start of the buffer
void CaptureRam_Begin(void)
{
    capture_begin(&s_w, g_ctrlf_capture, CAPTURE_RAM_BYTES, SCANNER_HW_ADC_RATE_HZ);
    flush_to_ram();
}

// adds one block of iq samples to the capture returns false when the buffer is full
bool CaptureRam_Add(capture_rec_t *rec, const int16_t *iq)
{
    const bool ok = capture_add(&s_w, rec, iq);
    flush_to_ram();
    return ok;
}

// marks the capture as complete so the laptop tools know it finished
void CaptureRam_Finish(void)
{
    capture_finish(&s_w);
    flush_to_ram();
}

// how much of the 128kb buffer is used so far
uint32_t CaptureRam_BytesUsed(void)
{
    return s_w.used;
}

// fills the buffer with fake data (a ramp and a fake tag tone) to test the laptop dump without any rf
void CaptureRam_SelfTest(void)
{
    static int16_t iq[2u * 1000u];
    CaptureRam_Begin();

    for (uint32_t k = 0; k < 1000u; k++) {          /* ramp */
        iq[2u * k] = (int16_t)(k * 32);
        iq[2u * k + 1u] = (int16_t)(-(int32_t)k * 32);
    }
    capture_rec_t rec = {.time_us = HAL_GetTick() * 1000u, .rf_hz = CTRLF_CH0_HZ,
                         .n_pairs = 1000u,
                         .flags = CAPTURE_REC_HOP_START | CAPTURE_REC_SWEEP_START};
    CaptureRam_Add(&rec, iq);

    /* 2.13 kHz, 1/3-duty square wave at 500 kS/s: ~234 samples per period */
    for (uint32_t k = 0; k < 1000u; k++) {
        const uint32_t ph = (k * (uint32_t)CTRLF_PILOT_NOMINAL_HZ) % SCANNER_HW_ADC_RATE_HZ;
        const int16_t v = (ph < SCANNER_HW_ADC_RATE_HZ / 3u) ? 2000 : -1000;
        iq[2u * k] = v;
        iq[2u * k + 1u] = (int16_t)(v / 2);
    }
    rec.time_us = HAL_GetTick() * 1000u;
    rec.rf_hz = CTRLF_CH0_HZ + CTRLF_CH_SPACING_HZ;
    rec.flags = CAPTURE_REC_HOP_START;
    CaptureRam_Add(&rec, iq);

    CaptureRam_Finish();
}
