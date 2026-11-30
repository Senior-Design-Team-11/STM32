#ifndef RF_BUS_H
#define RF_BUS_H

/*
 * Shared RF configuration bus (SPI3: RF_CFG_CLK = PC10, RF_CFG_DATA = PB2).
 * Two chips listen on the same clock/data lines; each has its own latch pin:
 *
 *   LMX2571 synthesizer   PLL_LE    (PD4)  24-bit words, MSB first.
 *                                         LE low while shifting, rising edge latches.
 *                                         LE idles HIGH so the chip ignores other traffic
 *                                         (LMX2571 datasheet p.7 and 7.5).
 *   PE43711 attenuator    TX_DSA_LE (PD6)  8-bit word, LSB first. LE low while shifting,
 *                                         then pulse high to latch. LE idles LOW
 *                                         (PE43711 datasheet "Serial interface", Table 7).
 *
 * SPI3 is mode 0 (data sampled on the rising edge, which both chips need), 8-bit,
 * 54 MHz / 8 = 6.75 MHz, under the PE43711's 10 MHz limit. There is no MISO.
 *
 * Only call these from the main loop (not from interrupts): there is no locking.
 */

#include "main.h"

void RfBus_Init(void);

/* Send one 24-bit word to the LMX2571 (bit 23 = R/W must be 0). */
HAL_StatusTypeDef RfBus_WritePll(uint32_t word24);

/* Send one 8-bit attenuation word to the PE43711 (D7 must be 0). */
HAL_StatusTypeDef RfBus_WriteDsa(uint8_t word);

#endif
