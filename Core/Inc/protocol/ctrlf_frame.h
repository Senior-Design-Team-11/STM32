#ifndef CTRLF_FRAME_H
#define CTRLF_FRAME_H

/*
 * Tag command / reply frames and Manchester coding.
 * FORMAT IS A PLACEHOLDER (ctrlf_params.h) until Max confirms it.
 *
 *   Command (scanner -> tag):  AA AA D3 | cmd | id[8]        | crc16 (hi, lo)
 *   Reply   (tag -> scanner):  AA AA D3 | id[8] | txn         | crc16 (hi, lo)
 *   The CRC covers everything after the sync byte (D3).
 *
 * Manchester: each bit becomes two half-bits ("chips"), MSB first.
 * bit 1 = low then high (0,1); bit 0 = high then low (1,0). Every bit has a
 * transition in the middle, which is what lets the tag (and the scanner, for
 * replies) recover the timing from an imprecise clock.
 *
 * Pure C, no HAL.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ctrlf_params.h"

#define CTRLF_HDR_LEN        (CTRLF_PREAMBLE_LEN + 1u)                       /* AA AA D3 */
#define CTRLF_CMD_FRAME_LEN  (CTRLF_HDR_LEN + CTRLF_CMD_PAYLOAD_LEN + 2u)     /* 14 bytes */
#define CTRLF_REPLY_FRAME_LEN (CTRLF_HDR_LEN + CTRLF_REPLY_PAYLOAD_LEN + 2u)  /* 14 bytes */

/* Build a command frame into out[CTRLF_CMD_FRAME_LEN]. Returns its length. */
size_t ctrlf_build_cmd(ctrlf_cmd_t cmd, const uint8_t id[CTRLF_TAG_ID_LEN], uint8_t *out);

/* Check a command frame (what the tag does). Fills cmd/id if valid. */
bool ctrlf_parse_cmd(const uint8_t *frame, size_t len, ctrlf_cmd_t *cmd,
                     uint8_t id[CTRLF_TAG_ID_LEN]);

/* Build a reply frame (for tests and the simulator; the tag sends these). */
size_t ctrlf_build_reply(const uint8_t id[CTRLF_TAG_ID_LEN], uint8_t txn, uint8_t *out);

/* Check a reply frame: preamble, sync and CRC. Fills id/txn if valid. */
bool ctrlf_parse_reply(const uint8_t *frame, size_t len, uint8_t id[CTRLF_TAG_ID_LEN],
                       uint8_t *txn);

/* Bytes -> chips (one per uint8_t, 0 or 1). chips needs 16 * n entries. */
size_t manchester_encode(const uint8_t *bytes, size_t n, uint8_t *chips);

/* Chips -> bytes. n_chips must be a multiple of 16. Returns false on an
 * invalid pair (0,0 or 1,1): that's a bit error, or lost timing. */
bool manchester_decode(const uint8_t *chips, size_t n_chips, uint8_t *bytes);

#endif /* CTRLF_FRAME_H */
