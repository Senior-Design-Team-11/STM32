#ifndef LMX2571_REGS_H
#define LMX2571_REGS_H

/*
 * LMX2571 register values (pure C, no HAL, so it is unit-tested on the laptop).
 *
 * Source: TI LMX2571 datasheet SNAS654A (rev. July 2016), section 7.5 (serial
 * format, power-up order) and 7.6 (register map). Page numbers are in the .c file.
 *
 * Our setup (RF board netlist):
 *   - OSCin: 40 MHz CMOS oscillator X1 (M602-040.0M), single-ended.
 *   - Internal VCO ("synthesizer mode"), no external VCO.
 *   - RFoutTx -> PE43711 attenuator -> GRF5509 amplifier (transmit).
 *   - RFoutRx -> ADL5380 LO input (receive). Both outputs on at once, same
 *     frequency, so the receiver is coherent with the transmitter.
 *   - TrCtl and FSK pins tied to GND; MUXout -> PLL_LOCK (PC0) as lock detect.
 *
 * Frequency plan (one plan covers 902-928 MHz with 1 Hz steps):
 *   fPD  = 40 MHz / pre-divider 1 * MULT 1 / post-divider 1 = 40 MHz
 *   fVCO = fPD * prescaler 2 * N              (datasheet eq. 2)
 *   fOUT = fVCO / (CHDIV1 5 * CHDIV2 1)       (section 7.3.8)
 *   => fOUT = 16 MHz * N, N = Nint + NUM / DEN, DEN = 16,000,000
 *   => Nint = f / 16 MHz, NUM = f mod 16 MHz (in Hz).
 *   915 MHz: fVCO = 4575 MHz (inside the 4300-5376 MHz VCO range), N = 57.1875.
 */

#include <stdbool.h>
#include <stdint.h>

#define LMX2571_OSCIN_HZ        40000000u
#define LMX2571_HZ_PER_N        16000000u     /* fOUT per unit of N, see above */
#define LMX2571_DEN             16000000u     /* fractional denominator: 1 Hz resolution */

/* Only allow the US ISM band; anything else is a programming mistake. */
#define LMX2571_MIN_HZ          902000000u
#define LMX2571_MAX_HZ          928000000u

/* One register write: 7-bit address + 16-bit data (R/W bit is always 0 = write). */
typedef struct {
    uint8_t  addr;
    uint16_t data;
} lmx2571_write_t;

typedef struct {
    uint32_t rf_hz;          /* output frequency on both RFoutTx and RFoutRx */
    uint8_t  tx_pwr;         /* OUTBUF_TX_PWR, 0..31 (datasheet Fig. 61) */
    uint8_t  rx_pwr;         /* OUTBUF_RX_PWR, 0..31 */
    uint8_t  cp_current;     /* CP_IUP = CP_IDN, 1..31, x 156.25 uA each */
} lmx2571_cfg_t;

/* Full power-up list: R60, R58, R53, ..., R1, then R0 (datasheet 7.5.1 step 6). */
#define LMX2571_INIT_WRITES     45u   /* 12 + R32..R1 (32) + R0 */

/* Frequency change: R4, R2, R1, then R0 with FCAL_EN = 1 (datasheet 7.5.2). */
#define LMX2571_FREQ_WRITES     4u

/* Value for R0 that resets every register to its POR value (RESET bit is self-clearing). */
#define LMX2571_R0_RESET        0x2002u

void lmx2571_default_cfg(lmx2571_cfg_t *cfg, uint32_t rf_hz);

/* Fill out[LMX2571_INIT_WRITES]. Returns false if rf_hz is out of range. */
bool lmx2571_build_init(const lmx2571_cfg_t *cfg, lmx2571_write_t out[LMX2571_INIT_WRITES]);

/* Fill out[LMX2571_FREQ_WRITES] to retune F1. Returns false if rf_hz is out of range. */
bool lmx2571_build_freq(uint32_t rf_hz, lmx2571_write_t out[LMX2571_FREQ_WRITES]);

/* The 24-bit word sent on the wire: R/W(0) | addr[6:0] | data[15:0], MSB first. */
static inline uint32_t lmx2571_word(lmx2571_write_t w)
{
    return ((uint32_t)(w.addr & 0x7Fu) << 16) | w.data;
}

/* Frequency the registers actually produce (for checking). */
double lmx2571_out_hz(uint32_t n_int, uint32_t num);

#endif
