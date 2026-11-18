/*
 * protocol/: CRC-16, Manchester coding, command/reply frames, capture format.
 */
#include "capture.h"
#include "crc16.h"
#include "ctrlf_frame.h"
#include "unit.h"

#include <string.h>

static const uint8_t ID[CTRLF_TAG_ID_LEN] = {0x10, 0x32, 0x54, 0x76, 0x98, 0xBA, 0xDC, 0xFE};

static void test_crc_check_value(void)
{
    CHECK_EQ_INT(crc16_ccitt((const uint8_t *)"123456789", 9), 0x29B1);
    CHECK_EQ_INT(crc16_ccitt(NULL, 0), 0xFFFF);
    const uint16_t part = crc16_ccitt((const uint8_t *)"1234", 4);
    CHECK_EQ_INT(crc16_ccitt_update(part, (const uint8_t *)"56789", 5), 0x29B1);
}

static void test_manchester_round_trip(void)
{
    const uint8_t in[3] = {0x00, 0xFF, 0xA5};
    uint8_t chips[48], out[3];
    CHECK_EQ_INT(manchester_encode(in, 3, chips), 48);
    /* 0xA5 = 1010 0101: first bit 1 -> (0,1), second bit 0 -> (1,0) */
    CHECK(chips[32] == 0 && chips[33] == 1 && chips[34] == 1 && chips[35] == 0);
    /* every bit has a mid-bit transition */
    for (int k = 0; k < 48; k += 2) CHECK(chips[k] != chips[k + 1]);
    CHECK(manchester_decode(chips, 48, out));
    CHECK(memcmp(in, out, 3) == 0);
    chips[10] = chips[11];                 /* break one pair */
    CHECK(!manchester_decode(chips, 48, out));
    CHECK(!manchester_decode(chips, 47, out));
}

static void test_cmd_frame(void)
{
    uint8_t f[CTRLF_CMD_FRAME_LEN];
    CHECK_EQ_INT(ctrlf_build_cmd(CTRLF_CMD_RANGE, ID, f), CTRLF_CMD_FRAME_LEN);
    CHECK(f[0] == 0xAA && f[1] == 0xAA && f[2] == 0xD3 && f[3] == CTRLF_CMD_RANGE);
    ctrlf_cmd_t cmd;
    uint8_t id[CTRLF_TAG_ID_LEN];
    CHECK(ctrlf_parse_cmd(f, sizeof f, &cmd, id));
    CHECK_EQ_INT(cmd, CTRLF_CMD_RANGE);
    CHECK(memcmp(id, ID, sizeof id) == 0);
}

/* Requirement 2.2: every single-bit error is caught. Try all of them. */
static void test_every_single_bit_error_caught(void)
{
    uint8_t f[CTRLF_REPLY_FRAME_LEN], id[CTRLF_TAG_ID_LEN], txn;
    ctrlf_build_reply(ID, 7, f);
    CHECK(ctrlf_parse_reply(f, sizeof f, id, &txn));
    CHECK_EQ_INT(txn, 7);
    int missed = 0;
    for (size_t byte = 0; byte < sizeof f; byte++) {
        for (int bit = 0; bit < 8; bit++) {
            f[byte] ^= (uint8_t)(1u << bit);
            if (ctrlf_parse_reply(f, sizeof f, id, &txn)) missed++;
            f[byte] ^= (uint8_t)(1u << bit);
        }
    }
    CHECK_EQ_INT(missed, 0);
}

static void test_capture_round_trip(void)
{
    static uint8_t buf[4096];
    capture_writer_t w;
    CHECK(capture_begin(&w, buf, sizeof buf, 500000u));
    int16_t iq[2 * 100];
    for (int k = 0; k < 200; k++) iq[k] = (int16_t)(k * 300 - 30000);
    capture_rec_t rec = {.time_us = 1234, .rf_hz = 902750000u, .n_pairs = 100,
                         .flags = CAPTURE_REC_HOP_START | CAPTURE_REC_SWEEP_START,
                         .tx_atten_qdb = 40, .fwd_det_raw = 2048, .heading_cdeg = -9000};
    CHECK(capture_add(&w, &rec, iq));
    rec.rf_hz = 903250000u;
    rec.flags = CAPTURE_REC_HOP_START;
    CHECK(capture_add(&w, &rec, iq));

    /* readable before capture_finish (partial capture) */
    capture_reader_t r;
    CHECK_EQ_INT(capture_open(&r, buf, sizeof buf), CAPTURE_OK);
    CHECK(!r.complete);
    CHECK_EQ_INT(r.count, 2);
    capture_finish(&w);
    CHECK_EQ_INT(capture_open(&r, buf, sizeof buf), CAPTURE_OK);
    CHECK(r.complete);
    CHECK_EQ_INT(r.adc_rate_hz, 500000);

    capture_rec_t got;
    const uint8_t *s;
    CHECK_EQ_INT(capture_next(&r, &got, &s), CAPTURE_OK);
    CHECK_EQ_INT(got.seq, 0);
    CHECK_EQ_INT(got.rf_hz, 902750000u);
    CHECK_EQ_INT(got.heading_cdeg, -9000);
    CHECK_EQ_INT(got.flags, CAPTURE_REC_HOP_START | CAPTURE_REC_SWEEP_START);
    int16_t i, q;
    capture_sample(s, 99, &i, &q);
    CHECK_EQ_INT(i, iq[198]);
    CHECK_EQ_INT(q, iq[199]);
    CHECK_EQ_INT(capture_next(&r, &got, &s), CAPTURE_OK);
    CHECK_EQ_INT(got.seq, 1);
    CHECK_EQ_INT(capture_next(&r, &got, &s), CAPTURE_END);

    /* corruption is detected */
    buf[CAPTURE_HDR_BYTES + CAPTURE_REC_HDR_BYTES + 5] ^= 0x01;
    capture_open(&r, buf, sizeof buf);
    CHECK_EQ_INT(capture_next(&r, &got, &s), CAPTURE_BAD_RECORD);

    /* full buffer refuses, doesn't overrun */
    capture_begin(&w, buf, CAPTURE_HDR_BYTES + 100, 500000u);
    CHECK(!capture_add(&w, &rec, iq));
    CHECK_EQ_INT(capture_open(&r, (const uint8_t *)"not a capture at all, nope....", 31), CAPTURE_BAD_HEADER);
}

int main(void)
{
    RUN(test_crc_check_value);
    RUN(test_manchester_round_trip);
    RUN(test_cmd_frame);
    RUN(test_every_single_bit_error_caught);
    RUN(test_capture_round_trip);
    return UNIT_SUMMARY();
}
