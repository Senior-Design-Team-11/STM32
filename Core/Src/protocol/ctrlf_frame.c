#include "ctrlf_frame.h"
#include "crc16.h"

#include <string.h>

// writes the AA AA D3 start of every frame
static size_t put_header(uint8_t *out)
{
    out[0] = (uint8_t)(CTRLF_PREAMBLE >> 8);
    out[1] = (uint8_t)CTRLF_PREAMBLE;
    out[2] = CTRLF_SYNC_BYTE;
    return CTRLF_HDR_LEN;
}

// checks a frame starts with AA AA D3
static bool header_ok(const uint8_t *f)
{
    return f[0] == (uint8_t)(CTRLF_PREAMBLE >> 8) && f[1] == (uint8_t)CTRLF_PREAMBLE &&
           f[2] == CTRLF_SYNC_BYTE;
}

// adds the crc to the end of a frame (covers everything after D3)
static size_t put_crc(uint8_t *frame, size_t len)
{
    const uint16_t crc = crc16_ccitt(frame + CTRLF_HDR_LEN, len - CTRLF_HDR_LEN);
    frame[len] = (uint8_t)(crc >> 8);
    frame[len + 1u] = (uint8_t)crc;
    return len + 2u;
}

// checks the crc at the end of a frame matches
static bool crc_ok(const uint8_t *frame, size_t len)
{
    const uint16_t crc = crc16_ccitt(frame + CTRLF_HDR_LEN, len - CTRLF_HDR_LEN - 2u);
    return frame[len - 2u] == (uint8_t)(crc >> 8) && frame[len - 1u] == (uint8_t)crc;
}

// builds a command frame scanner to tag header then command then 8 byte id then crc
size_t ctrlf_build_cmd(ctrlf_cmd_t cmd, const uint8_t id[CTRLF_TAG_ID_LEN], uint8_t *out)
{
    size_t n = put_header(out);
    out[n++] = (uint8_t)cmd;
    memcpy(out + n, id, CTRLF_TAG_ID_LEN);
    n += CTRLF_TAG_ID_LEN;
    return put_crc(out, n);
}

// checks a command frame and pulls out the command and id (this is the tags side)
bool ctrlf_parse_cmd(const uint8_t *f, size_t len, ctrlf_cmd_t *cmd, uint8_t id[CTRLF_TAG_ID_LEN])
{
    if (f == NULL || len != CTRLF_CMD_FRAME_LEN || !header_ok(f) || !crc_ok(f, len)) {
        return false;
    }
    *cmd = (ctrlf_cmd_t)f[CTRLF_HDR_LEN];
    memcpy(id, f + CTRLF_HDR_LEN + 1u, CTRLF_TAG_ID_LEN);
    return true;
}

// builds a reply frame tag to scanner only the tests and simulator use this
size_t ctrlf_build_reply(const uint8_t id[CTRLF_TAG_ID_LEN], uint8_t txn, uint8_t *out)
{
    size_t n = put_header(out);
    memcpy(out + n, id, CTRLF_TAG_ID_LEN);
    n += CTRLF_TAG_ID_LEN;
    out[n++] = txn;
    return put_crc(out, n);
}

// checks a reply frame and pulls out the id and transaction number
bool ctrlf_parse_reply(const uint8_t *f, size_t len, uint8_t id[CTRLF_TAG_ID_LEN], uint8_t *txn)
{
    if (f == NULL || len != CTRLF_REPLY_FRAME_LEN || !header_ok(f) || !crc_ok(f, len)) {
        return false;
    }
    memcpy(id, f + CTRLF_HDR_LEN, CTRLF_TAG_ID_LEN);
    *txn = f[CTRLF_HDR_LEN + CTRLF_TAG_ID_LEN];
    return true;
}

// turns bytes into manchester chips each bit becomes 2 halves 1 is low high 0 is high low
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

// turns chips back into bytes fails if two halves match since that means a bit error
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
