#ifndef LMX2571_H
#define LMX2571_H

/*
 * LMX2571 synthesizer driver: power-up, retune, power-down.
 * Register values come from lmx2571_regs.c; this file only does the I/O.
 */

#include "main.h"
#include <stdbool.h>
#include <stdint.h>

/* How long to wait for MUXout (PLL_LOCK) to go high after programming.
 * VCO calibration is ~140 us (datasheet p.6); lock adds a loop-bandwidth-dependent time. */
#define LMX2571_LOCK_TIMEOUT_MS  20u

/*
 * Power up and lock at rf_hz (902-928 MHz):
 * CE high, wait for the internal LDOs, reset, write R60..R0, wait for lock.
 * Returns HAL_OK when locked, HAL_TIMEOUT if it never locked, HAL_ERROR for a bad
 * frequency or an SPI failure.
 */
HAL_StatusTypeDef Lmx2571_PowerUp(uint32_t rf_hz);

/* Change frequency while powered (writes R4, R2, R1, R0 and waits for lock). */
HAL_StatusTypeDef Lmx2571_SetFrequency(uint32_t rf_hz);

/* CE low: synthesizer and both outputs off. */
void Lmx2571_PowerDown(void);

bool Lmx2571_IsPowered(void);
uint32_t Lmx2571_FrequencyHz(void);    /* 0 when powered down */

#endif
