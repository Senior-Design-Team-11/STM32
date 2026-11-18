#include "ctrlf_frame.h"
#include "crc16.h"

#include <string.h>

static size_t put_header(uint8_t *out)
{
    out[0] = (uint8_t)(CTRLF_PREAMBLE >> 8);
    out[1] = (uint8_t)CTRLF_PREAMBLE;
    out[2] = CTRLF_SYNC_BYTE;
    return CTRLF_HDR_LEN;
}

static bool header_ok(const uint8_t *f)
{
    return f[0] == (uint8_t)(CTRLF_PREAMBLE >> 8) && f[1] == (uint8_t)CTRLF_PREAMBLE &&
           f[2] == CTRLF_SYNC_BYTE;
}

static size_t put_crc(uint8_t *frame, size_t len)
{
    const uint16_t crc = crc16_ccitt(frame + CTRLF_HDR_LEN, len - CTRLF_HDR_LEN);
    frame[len] = (uint8_t)(crc >> 8);
    frame[len + 1u] = (uint8_t)crc;
    return len + 2u;
}

static bool crc_ok(const uint8_t *frame, size_t len)
{
    const uint16_t crc = crc16_ccitt(frame + CTRLF_HDR_LEN, len - CTRLF_HDR_LEN - 2u);
    return frame[len - 2u] == (uint8_t)(crc >> 8) && frame[len - 1u] == (uint8_t)crc;
}

size_t ctrlf_build_cmd(ctrlf_cmd_t cmd, const uint8_t id[CTRLF_TAG_ID_LEN], uint8_t *out)
{
    size_t n = put_header(out);
    out[n++] = (uint8_t)cmd;
    memcpy(out + n, id, CTRLF_TAG_ID_LEN);
    n += CTRLF_TAG_ID_LEN;
    return put_crc(out, n);
}

bool ctrlf_parse_cmd(const uint8_t *f, size_t len, ctrlf_cmd_t *cmd, uint8_t id[CTRLF_TAG_ID_LEN])
{
    if (f == NULL || len != CTRLF_CMD_FRAME_LEN || !header_ok(f) || !crc_ok(f, len)) {
        return false;
    }
    *cmd = (ctrlf_cmd_t)f[CTRLF_HDR_LEN];
    memcpy(id, f + CTRLF_HDR_LEN + 1u, CTRLF_TAG_ID_LEN);
    return true;
}

size_t ctrlf_build_reply(const uint8_t id[CTRLF_TAG_ID_LEN], uint8_t txn, uint8_t *out)
{
    size_t n = put_header(out);
    memcpy(out + n, id, CTRLF_TAG_ID_LEN);
    n += CTRLF_TAG_ID_LEN;
    out[n++] = txn;
    return put_crc(out, n);
}

bool ctrlf_parse_reply(const uint8_t *f, size_t len, uint8_t id[CTRLF_TAG_ID_LEN], uint8_t *txn)
{
    if (f == NULL || len != CTRLF_REPLY_FRAME_LEN || !header_ok(f) || !crc_ok(f, len)) {
        return false;
    }
    memcpy(id, f + CTRLF_HDR_LEN, CTRLF_TAG_ID_LEN);
    *txn = f[CTRLF_HDR_LEN + CTRLF_TAG_ID_LEN];
    return true;
}

size_t manchester_encode(const uint8_t *bytes, size_t n, uint8_t *chips)
{
    size_t c = 0;
    for (size_t i = 0; i < n; i++) {
        for (int b = 7; b >= 0; b--) {
            const uint8_t bit = (uint8_t)((bytes[i] >> b) & 1u);
            chips[c++] = bit ? 0u : 1u;   /* first half */
            chips[c++] = bit ? 1u : 0u;   /* second half */
        }
    }
    return c;
}

bool manchester_decode(const uint8_t *chips, size_t n_chips, uint8_t *bytes)
{
    if ((n_chips % 16u) != 0u) {
        return false;
    }
    for (size_t i = 0; i < n_chips / 16u; i++) {
        uint8_t v = 0;
        for (int b = 0; b < 8; b++) {
            const uint8_t a = chips[16u * i + 2u * (size_t)b];
            const uint8_t z = chips[16u * i + 2u * (size_t)b + 1u];
            if (a == z) {
                return false;
            }
            v = (uint8_t)((v << 1) | (z ? 1u : 0u));
        }
        bytes[i] = v;
    }
    return true;
}
