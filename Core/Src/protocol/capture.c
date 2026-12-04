/*
 * Raw I/Q capture format. See capture.h for the layout.
 * Fields are written byte by byte so the layout doesn't depend on the
 * compiler's struct packing or the CPU's byte order.
 */
#include "capture.h"
#include "crc16.h"

#include <string.h>

static const char MAGIC[8] = {'C', 'T', 'R', 'L', 'F', 'C', 'A', 'P'};

// write and read 16 and 32 bit numbers byte by byte (low byte first) so the format is the same everywhere
static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

// how many bytes one record takes 28 byte header plus 4 bytes per iq pair
uint32_t capture_record_bytes(uint32_t n_pairs)
{
    return CAPTURE_REC_HDR_BYTES + 4u * n_pairs;
}

// writes the 32 byte file header magic version sample rate record count bytes used flags
static void write_file_header(capture_writer_t *w, uint32_t adc_rate_hz, uint32_t flags)
{
    uint8_t *h = w->buf;
    memcpy(h, MAGIC, 8);
    put16(h + 8, CAPTURE_VERSION);
    put16(h + 10, CAPTURE_HDR_BYTES);
    put32(h + 12, adc_rate_hz);
    put32(h + 16, w->count);
    put32(h + 20, w->used);
    put32(h + 24, flags);
    put32(h + 28, 0);
}

// starts a new capture in a buffer
bool capture_begin(capture_writer_t *w, uint8_t *buf, uint32_t cap, uint32_t adc_rate_hz)
{
    if (w == NULL || buf == NULL || cap < CAPTURE_HDR_BYTES) {
        return false;
    }
    w->buf = buf;
    w->cap = cap;
    w->used = CAPTURE_HDR_BYTES;
    w->count = 0;
    write_file_header(w, adc_rate_hz, 0);
    return true;
}

// adds one block of samples with its header and crc then updates the file header
// so even a half finished capture can still be read
bool capture_add(capture_writer_t *w, capture_rec_t *rec, const int16_t *iq)
{
    const uint32_t need = capture_record_bytes(rec->n_pairs);
    if (w->used + need > w->cap) {
        return false;
    }
    uint8_t *p = w->buf + w->used;
    rec->seq = w->count;
    put32(p + 0, CAPTURE_REC_MAGIC);
    put32(p + 4, rec->seq);
    put32(p + 8, rec->time_us);
    put32(p + 12, rec->rf_hz);
    put16(p + 16, rec->n_pairs);
    put16(p + 18, rec->flags);
    put16(p + 20, rec->tx_atten_qdb);
    put16(p + 22, rec->fwd_det_raw);
    put16(p + 24, (uint16_t)rec->heading_cdeg);
    uint8_t *s = p + CAPTURE_REC_HDR_BYTES;
    for (uint32_t k = 0; k < 2u * rec->n_pairs; k++) {
        put16(s + 2u * k, (uint16_t)iq[k]);
    }
    uint16_t crc = crc16_ccitt(p, 26);
    crc = crc16_ccitt_update(crc, s, 4u * rec->n_pairs);
    put16(p + 26, crc);

    w->used += need;
    w->count++;
    /* keep the header current so a partial capture can still be read */
    put32(w->buf + 16, w->count);
    put32(w->buf + 20, w->used);
    return true;
}

// sets the complete flag in the header
void capture_finish(capture_writer_t *w)
{
    put32(w->buf + 24, get32(w->buf + 24) | CAPTURE_FILE_COMPLETE);
}

// laptop side checks the header and gets ready to read records
capture_status_t capture_open(capture_reader_t *r, const uint8_t *buf, uint32_t len)
{
    memset(r, 0, sizeof *r);
    if (buf == NULL || len < CAPTURE_HDR_BYTES || memcmp(buf, MAGIC, 8) != 0 ||
        get16(buf + 8) != CAPTURE_VERSION || get16(buf + 10) != CAPTURE_HDR_BYTES) {
        return CAPTURE_BAD_HEADER;
    }
    const uint32_t used = get32(buf + 20);
    r->buf = buf;
    r->len = (used < len) ? used : len;
    r->pos = CAPTURE_HDR_BYTES;
    r->adc_rate_hz = get32(buf + 12);
    r->count = get32(buf + 16);
    r->complete = (get32(buf + 24) & CAPTURE_FILE_COMPLETE) != 0u;
    return CAPTURE_OK;
}

// reads the next record and checks its crc returns CAPTURE_END when theres no more
capture_status_t capture_next(capture_reader_t *r, capture_rec_t *rec, const uint8_t **iq)
{
    if (r->pos >= r->len) {
        return CAPTURE_END;
    }
    if (r->len - r->pos < CAPTURE_REC_HDR_BYTES) {
        return CAPTURE_BAD_RECORD;
    }
    const uint8_t *p = r->buf + r->pos;
    if (get32(p) != CAPTURE_REC_MAGIC) {
        return CAPTURE_BAD_RECORD;
    }
    rec->seq          = get32(p + 4);
    rec->time_us      = get32(p + 8);
    rec->rf_hz        = get32(p + 12);
    rec->n_pairs      = get16(p + 16);
    rec->flags        = get16(p + 18);
    rec->tx_atten_qdb = get16(p + 20);
    rec->fwd_det_raw  = get16(p + 22);
    rec->heading_cdeg = (int16_t)get16(p + 24);
    const uint32_t need = capture_record_bytes(rec->n_pairs);
    if (r->len - r->pos < need) {
        return CAPTURE_BAD_RECORD;
    }
    uint16_t crc = crc16_ccitt(p, 26);
    crc = crc16_ccitt_update(crc, p + CAPTURE_REC_HDR_BYTES, 4u * rec->n_pairs);
    if (crc != get16(p + 26)) {
        return CAPTURE_BAD_RECORD;
    }
    *iq = p + CAPTURE_REC_HDR_BYTES;
    r->pos += need;
    return CAPTURE_OK;
}

// pulls the I and Q values for sample k out of a record
void capture_sample(const uint8_t *iq, uint32_t k, int16_t *i, int16_t *q)
{
    *i = (int16_t)get16(iq + 4u * k);
    *q = (int16_t)get16(iq + 4u * k + 2u);
}
