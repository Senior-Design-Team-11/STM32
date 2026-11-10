/*
 * Laptop-only C versions of the FFT bit-reversal helpers.
 *
 * On the STM32 these come from arm_bitreversal2.S (ARM assembly), which can't
 * be built on a laptop. Same algorithm as the C version in later CMSIS-DSP
 * releases (arm_bitreversal2.c, Apache-2.0, Copyright ARM Limited).
 */
#include <stdint.h>

void arm_bitreversal_32(uint32_t *pSrc, const uint16_t bitRevLen, const uint16_t *pBitRevTab)
{
    for (uint32_t i = 0; i < bitRevLen; i += 2) {
        const uint32_t a = pBitRevTab[i] >> 2;
        const uint32_t b = pBitRevTab[i + 1] >> 2;
        uint32_t tmp;

        tmp = pSrc[a];         /* real part */
        pSrc[a] = pSrc[b];
        pSrc[b] = tmp;

        tmp = pSrc[a + 1];     /* imaginary part */
        pSrc[a + 1] = pSrc[b + 1];
        pSrc[b + 1] = tmp;
    }
}

void arm_bitreversal_16(uint16_t *pSrc, const uint16_t bitRevLen, const uint16_t *pBitRevTab)
{
    for (uint32_t i = 0; i < bitRevLen; i += 2) {
        const uint32_t a = pBitRevTab[i] >> 2;
        const uint32_t b = pBitRevTab[i + 1] >> 2;
        uint16_t tmp;

        tmp = pSrc[a];
        pSrc[a] = pSrc[b];
        pSrc[b] = tmp;

        tmp = pSrc[a + 1];
        pSrc[a + 1] = pSrc[b + 1];
        pSrc[b + 1] = tmp;
    }
}
