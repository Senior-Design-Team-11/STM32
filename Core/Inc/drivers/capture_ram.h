#ifndef CAPTURE_RAM_H
#define CAPTURE_RAM_H

/*
 * Raw I/Q capture into RAM, for bring-up and DSP tuning.
 *
 * The firmware writes sample blocks into g_ctrlf_capture (capture.h format).
 * The laptop then reads that RAM over SWD with tools/capture_dump.sh, and
 * tools/replay runs the same DSP code on it. The scanner PCB has no UART/USB
 * data path, so SWD is the way out. Works the same on the Nucleo.
 *
 * Typical use (once the AD7380 driver exists):
 *     CaptureRam_Begin();
 *     for each channel:  CaptureRam_Add(&rec, iq_block)   // rec.flags HOP_START etc.
 *     CaptureRam_Finish();                               // then run capture_dump.sh
 *
 * 128 KB holds ~6 full channel dwells of raw samples (10 ms at 500 kS/s each).
 */

#include <stdbool.h>
#include <stdint.h>

#include "capture.h"

#define CAPTURE_RAM_BYTES  (128u * 1024u)

/* The buffer tools/capture_dump.sh reads (found by name in the .elf). */
extern uint8_t g_ctrlf_capture[CAPTURE_RAM_BYTES];

void CaptureRam_Begin(void);
bool CaptureRam_Add(capture_rec_t *rec, const int16_t *iq);   /* false when full */
void CaptureRam_Finish(void);
uint32_t CaptureRam_BytesUsed(void);

/*
 * Fill the buffer with a known pattern (two records: a ramp, and a 2.13 kHz
 * square wave on I and Q) and finish. Use it to check the SWD dump path on
 * the Nucleo today: flash, run, dump, then tools/replay --list should show
 * 2 records with good CRCs.
 */
void CaptureRam_SelfTest(void);

#endif /* CAPTURE_RAM_H */
