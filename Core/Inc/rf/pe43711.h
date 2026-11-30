#ifndef PE43711_H
#define PE43711_H

/*
 * PE43711 TX step attenuator (U3 on the RF board), serial mode (P/S tied high).
 * Attenuation is in quarter-dB steps: 0 = 0 dB ... 127 = 31.75 dB.
 * Word = attenuation x 4, D7 = 0 (datasheet Table 5 and Figure 2).
 * The part powers up at 31.75 dB (datasheet "Power-up control settings").
 */

#include "main.h"
#include <stdint.h>

#define PE43711_MAX_QDB  127u      /* 31.75 dB */

/* Set attenuation (clamped to 0..127). */
HAL_StatusTypeDef Pe43711_SetQdb(uint8_t qdb);

/* Last value written (the chip itself can't be read back). */
uint8_t Pe43711_Qdb(void);

#endif
