#ifndef AD7380_H
#define AD7380_H

/*
 * AD7380 dual 16-bit simultaneous-sampling ADC (U28 on the RF board): the I/Q sampler.
 * Source: Analog Devices AD7380/AD7381 datasheet Rev. A. Page numbers in the .c file.
 *
 * Wiring (RF board netlist):
 *   AINA (ADC A) = Q,  AINB (ADC B) = I.
 *   SPI2: SCLK = PB10, MOSI = PC1 -> SDI, MISO = PC2 <- SDOA. CS = PA15 (GPIO).
 *   SDOB goes to PE6, a plain GPIO, so we run the ADC in 1-WIRE mode: each CS frame
 *   is 32 clocks on SDOA, ADC A (Q) first, then ADC B (I).
 *
 * How a sample works (datasheet p.22):
 *   CS falling edge = both channels sample at the same instant and a conversion starts.
 *   The data clocked out in that frame is the PREVIOUS conversion (one-frame latency).
 *   Output is 16-bit two's complement, +/-2.5 V full scale with the internal reference.
 *
 * SPI mode 2 (CPOL = 1, CPHA = 1st edge): the ADC changes SDOA on SCLK rising edges and
 * reads SDI on falling edges, so the STM32 samples on falling edges (datasheet p.6-7).
 * 27 MHz SCLK -> 32 clocks take 1.19 us, inside the 2 us period at 500 kS/s.
 */

#include "main.h"
#include <stdint.h>

/* Hard reset, internal reference, 1-wire mode, then read CONFIGURATION2 back.
 * Waits 20 ms for the internal reference to settle (datasheet tSTARTUP 11 ms).
 * Returns HAL_OK if the readback matches, HAL_ERROR if the ADC didn't answer. */
HAL_StatusTypeDef Ad7380_Init(void);

/* Average time one sample took in the last capture (frame + store), in ns.
 * Must stay well under 1e9 / rate_hz (2000 ns at 500 kS/s). */
uint32_t Ad7380_LastNsPerSample(void);

/* Raw CONFIGURATION2 readback from the last Ad7380_Init() (for debugging). */
uint16_t Ad7380_LastReadback(void);

/*
 * Capture n_pairs simultaneous I/Q samples at rate_hz, paced by TIM2.
 * iq is filled interleaved: I0 Q0 I1 Q1 ... (raw ADC codes).
 * Interrupts are OFF for the whole block (n_pairs / rate_hz seconds), so keep blocks
 * short (10 ms = 5000 pairs at 500 kS/s is fine).
 * Returns the number of samples that were late (took longer than one period). 0 = good.
 */
uint32_t Ad7380_Capture(int16_t *iq, uint32_t n_pairs, uint32_t rate_hz);

#endif
