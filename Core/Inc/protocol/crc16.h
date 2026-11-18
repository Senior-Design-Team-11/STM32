#ifndef CRC16_H
#define CRC16_H

/*
 * CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflection, no final XOR.
 * (CTRLF_CRC16_POLY / CTRLF_CRC16_INIT.) Check value: "123456789" -> 0x29B1.
 *
 * Catches every single-bit error (tag requirement 2.2) and all burst errors
 * up to 16 bits. Used for the tag command/reply frames and capture records.
 */

#include <stddef.h>
#include <stdint.h>

uint16_t crc16_ccitt(const uint8_t *data, size_t len);

/* Continue a CRC over more data: crc16_ccitt_update(crc16_ccitt(a, n), b, m). */
uint16_t crc16_ccitt_update(uint16_t crc, const uint8_t *data, size_t len);

#endif /* CRC16_H */
