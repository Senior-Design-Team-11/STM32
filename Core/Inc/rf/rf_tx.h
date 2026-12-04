#ifndef RF_TX_H
#define RF_TX_H

/*
 * Transmit chain on/off: LMX2571 RFoutTx -> PE43711 attenuator -> GRF5509 amplifier.
 *
 * Amplifier control (RF board netlist):
 *   PA_EN  (PE9)  -> TPS22975 load switch ON: 4.4 V -> VDD_PA. 100k pull-down (R103).
 *   PA_VEN (PE11) -> Q1/Q2 level shifter: VEN1/VEN2 = VDD_PA when high. 100k pull-down (R107).
 *   The bias switch is fed from VDD_PA, so PA_EN must come first.
 *
 * Power-up order (SOFTWARE_TODO section 3): attenuator to max -> PA_EN -> PA_VEN ->
 * lower the attenuation. Power-down is the reverse.
 *
 * SAFETY LIMITS (until FWD_DET is calibrated against a power meter, the real
 * output power is unknown, so keep it low):
 *   - General commands use RF_TX_MIN_ATTEN_QDB. Search LOCATE and developer
 *     READ ID have separate fixed drive settings for manual 915 MHz tests.
 *   - RF_TX_MAX_ON_MS: the amplifier turns itself off after this long.
 *   - Refuses to turn on unless the PLL is locked; turns off if lock is lost.
 * Fault handlers already force PA_VEN/PA_EN/PLL_CE low (ScannerHW_RfEmergencyOff).
 */

#include "main.h"
#include <stdbool.h>
#include <stdint.h>

/* 15 dB. With ~0 dBm from the LMX2571, ~1.3 dB attenuator loss and an amplifier
 * gain of roughly 30 dB (TODO(Max): real number), that's ~+14 dBm out (estimate:
 * not measured): well below the 30 dBm ceiling. Was 20 dB for the first bring-up;
 * lowered 2026-12-01 for range tests. Lower further only after measuring the output. */
#define RF_TX_MIN_ATTEN_QDB   60u
/* Manual LOCATE only. Estimated +27 dBm at the SMA, pending calibration. */
#define RF_TX_LOCATE_ATTEN_QDB 21u
/* DEV READ ID on scanner CW only. Nominal +30 dBm, uncalibrated. */
#define RF_TX_DEV_READ_ID_ATTEN_QDB 9u

#define RF_TX_MAX_ON_MS       120000u     /* 2 minutes */

/* Delays for the switches to settle. TPS22975 rise time depends on the CT capacitor;
 * 5 ms is generous. */
#define RF_TX_PA_EN_SETTLE_MS   5u
#define RF_TX_PA_VEN_SETTLE_MS  1u

typedef enum {
    RF_TX_OK = 0,
    RF_TX_ERR_NOT_LOCKED = -1,      /* PLL not locked: refusing to transmit */
    RF_TX_ERR_BUS = -2,             /* SPI write to the attenuator failed */
} RfTx_Result;

/* Turn the amplifier on with the attenuator at atten_qdb (clamped to the minimum). */
RfTx_Result RfTx_On(uint8_t atten_qdb);
RfTx_Result RfTx_OnLocate(void);
RfTx_Result RfTx_OnDevReadId(void);

/* Change attenuation while on or off (clamped to the minimum while the amplifier is on). */
RfTx_Result RfTx_SetAtten(uint8_t atten_qdb);

/* Amplifier off (attenuator to max first). Safe to call any time. */
void RfTx_Off(void);

/* Call from the main loop: enforces the on-time limit and the lock check.
 * Returns true if it just turned the amplifier off. */
bool RfTx_Poll(void);

bool RfTx_IsOn(void);
uint32_t RfTx_MsLeft(void);          /* 0 when off */

/* FWD_DET (LT5538 RMS detector) on PA3 / ADC1 IN3, raw 12-bit reading.
 * Returns 0xFFFF if the ADC read failed. Not calibrated to dBm yet. */
uint16_t RfTx_ReadFwdDetRaw(void);

#endif
