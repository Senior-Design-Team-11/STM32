#include "crc16.h"
#include "ctrlf_params.h"

/* Bit-by-bit: small and fast enough for short frames (no 512-byte table). */
uint16_t crc16_ccitt_update(uint16_t crc, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ CTRLF_CRC16_POLY)
                                  : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

uint16_t crc16_ccitt(const uint8_t *data, size_t len)
{
    return crc16_ccitt_update(CTRLF_CRC16_INIT, data, len);
}
