#ifndef CAPTURE_H
#define CAPTURE_H

/*
 * Raw I/Q capture format, shared by the firmware (writes it into a RAM buffer)
 * and the laptop tools (read it back after dumping that RAM over SWD).
 *
 * Why RAM + SWD: on the scanner PCB the UART and USB data pins are not
 * connected; the Tag-Connect SWD port is the only data path to a laptop.
 *
 * Layout (all little-endian):
 *
 *   File header, 32 bytes
 *     0  char[8]  magic "CTRLFCAP"
 *     8  u16      version (CAPTURE_VERSION)
 *    10  u16      header bytes (32)
 *    12  u32      ADC sample rate, Hz
 *    16  u32      number of records
 *    20  u32      bytes used, including this header
 *    24  u32      flags (CAPTURE_FILE_COMPLETE once capture_finish() ran)
 *    28  u32      reserved (0)
 *
 *   Records, back to back. Each is one block of raw samples:
 *     0  u32      magic 0x4B4C4243 ("CBLK")
 *     4  u32      sequence number (0, 1, 2, ...)
 *     8  u32      timestamp, microseconds
 *    12  u32      RF channel frequency, Hz
 *    16  u16      number of I/Q pairs
 *    18  u16      flags (CAPTURE_REC_*)
 *    20  u16      TX attenuation, units of 0.25 dB
 *    22  u16      FWD_DET raw ADC reading
 *    24  i16      IMU heading, units of 0.01 deg
 *    26  u16      CRC-16 of bytes 0..25 + all sample bytes
 *    28  i16[2n]  samples, interleaved I0 Q0 I1 Q1 ... (raw AD7380 codes)
 *
 * The header is updated after every record, so a capture that stopped part
 * way (crash, halted debugger) is still readable up to the last full record.
 *
 * Pure C, no HAL.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CAPTURE_VERSION        1u
#define CAPTURE_HDR_BYTES      32u
#define CAPTURE_REC_HDR_BYTES  28u
#define CAPTURE_REC_MAGIC      0x4B4C4243u

/* File flags */
#define CAPTURE_FILE_COMPLETE  (1u << 0)

/* Record flags */
#define CAPTURE_REC_HOP_START   (1u << 0)  /* first block after a channel switch */
#define CAPTURE_REC_SWEEP_START (1u << 1)  /* first channel of a new ranging sweep */
#define CAPTURE_REC_BLANK       (1u << 2)  /* receiver should ignore (command being sent) */
#define CAPTURE_REC_PLL_UNLOCK  (1u << 3)  /* PLL_LOCK was low */
#define CAPTURE_REC_SETTLED     (1u << 4)  /* HOP_START block recorded after the PLL settled:
                                              the DSP need not drop CTRLF_HOP_SETTLE_MS */

typedef struct {
    uint32_t seq;
    uint32_t time_us;
    uint32_t rf_hz;
    uint16_t n_pairs;
    uint16_t flags;
    uint16_t tx_atten_qdb;
    uint16_t fwd_det_raw;
    int16_t  heading_cdeg;
} capture_rec_t;

/* ---- Writing (firmware) ---- */

typedef struct {
    uint8_t *buf;
    uint32_t cap;      /* buffer size, bytes */
    uint32_t used;
    uint32_t count;
} capture_writer_t;

/* Start a capture in buf (at least CAPTURE_HDR_BYTES). */
bool capture_begin(capture_writer_t *w, uint8_t *buf, uint32_t cap, uint32_t adc_rate_hz);

/* Append one block. rec->seq is filled in. Returns false if it doesn't fit. */
bool capture_add(capture_writer_t *w, capture_rec_t *rec, const int16_t *iq);

/* Mark the capture complete. */
void capture_finish(capture_writer_t *w);

/* ---- Reading (laptop tools, tests) ---- */

typedef enum {
    CAPTURE_OK = 0,
    CAPTURE_END,          /* no more records */
    CAPTURE_BAD_HEADER,   /* not a capture, or unsupported version */
    CAPTURE_BAD_RECORD,   /* magic, length or CRC wrong */
} capture_status_t;

typedef struct {
    const uint8_t *buf;
    uint32_t len;         /* min(file size, bytes used) */
    uint32_t pos;
    uint32_t adc_rate_hz;
    uint32_t count;       /* records according to the header */
    bool     complete;
} capture_reader_t;

capture_status_t capture_open(capture_reader_t *r, const uint8_t *buf, uint32_t len);

/* Next record. *iq points into the buffer: n_pairs * 4 bytes, read them
 * with capture_sample(). */
capture_status_t capture_next(capture_reader_t *r, capture_rec_t *rec, const uint8_t **iq);

/* Sample k (0-based pair index) from a record's sample bytes. */
void capture_sample(const uint8_t *iq, uint32_t k, int16_t *i, int16_t *q);

/* Bytes one record with n_pairs samples takes. */
uint32_t capture_record_bytes(uint32_t n_pairs);

#endif /* CAPTURE_H */
