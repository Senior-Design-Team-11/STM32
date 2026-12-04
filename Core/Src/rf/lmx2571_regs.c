/*
 * LMX2571 register values. See lmx2571_regs.h for the frequency plan.
 * Every constant below is from TI datasheet SNAS654A; the page is noted.
 */
#include "lmx2571_regs.h"

/* ---- Fixed choices for our board ------------------------------------- */
#define PRESCALER_DIV2     0u   /* R4[15] PLL_N_PRE: 0 = /2 (better phase noise), p.29 */
#define FRAC_ORDER_3RD     3u   /* R4[14:12]: 3rd-order delta-sigma, as in TI's example, p.46 */
#define CHDIV1_DIV5        1u   /* R6[9:8]: 1 = divide by 5, p.28 */
#define CHDIV2_DIV1        0u   /* R6[12:10]: 0 = divide by 1, p.28 */
#define PFD_DELAY          4u   /* R6[7:5]: fractional with N >= 22 -> use >= 3, p.28 */
#define MULT_BYPASS        1u   /* R6[4:0]: 1 = bypass, p.28 */
#define LF_R3              4u   /* R6[15:13]: 800 ohm (POR value), p.27 */
#define LF_R4              4u   /* R7[2:0]:   800 ohm (POR value), p.27 */
#define PLL_R_PRE          1u   /* R5[7:0] pre-divider, p.28 */
#define PLL_R              1u   /* R5[15:8] post-divider, p.28 */

/* MULT_WAIT = 20 us of OSCin cycles. Required even with MULT bypassed (p.23). */
#define MULT_WAIT          (LMX2571_OSCIN_HZ / 50000u)   /* 800 cycles at 40 MHz */

/* R0: bits 5:1 must be 1h (p.34). FCAL_EN = 1 starts VCO calibration. */
#define R0_BASE            0x0002u
#define R0_FCAL_EN         0x0001u

// checks the freq is one the pll can actually make with our setup
static bool in_range(uint32_t rf_hz)
{
    return rf_hz >= LMX2571_MIN_HZ && rf_hz <= LMX2571_MAX_HZ;
}

// fills in the default settings output power levels and charge pump current for a given freq
void lmx2571_default_cfg(lmx2571_cfg_t *cfg, uint32_t rf_hz)
{
    cfg->rf_hz = rf_hz;
    cfg->tx_pwr = 16u;       /* POR value. The attenuator sets the real TX level. */
    cfg->rx_pwr = 16u;       /* POR value. ADL5380 LO input. */
    cfg->cp_current = 8u;    /* 8 x 156.25 = 1250 uA each (2.5 mA total), TI's example, p.45.
                                TODO(Max): match whatever the loop filter (C121 390p, R76 680R)
                                was designed for. */
}

// splits the freq into the whole number and fraction parts of the pll divider
static void split_n(uint32_t rf_hz, uint32_t *n_int, uint32_t *num)
{
    *n_int = rf_hz / LMX2571_HZ_PER_N;
    *num = rf_hz % LMX2571_HZ_PER_N;     /* < DEN, because HZ_PER_N == DEN */
}

// builds register 4 which holds the whole number part of the divider plus a couple fixed settings
static uint16_t r4_value(uint32_t n_int)
{
    return (uint16_t)((PRESCALER_DIV2 << 15) | (FRAC_ORDER_3RD << 12) | (n_int & 0xFFFu));
}

/* R1/R17: DEN[23:16] in [15:8], NUM[23:16] in [7:0]. */
// builds register 1 the top bits of the fraction
static uint16_t r1_value(uint32_t num)
{
    return (uint16_t)((((LMX2571_DEN >> 16) & 0xFFu) << 8) | ((num >> 16) & 0xFFu));
}

// builds the full list of register writes for powering up R60 down to R0 (writing R0 last starts calibration)
bool lmx2571_build_init(const lmx2571_cfg_t *cfg, lmx2571_write_t out[LMX2571_INIT_WRITES])
{
    if (!in_range(cfg->rf_hz) || cfg->cp_current == 0u || cfg->cp_current > 31u ||
        cfg->tx_pwr > 31u || cfg->rx_pwr > 31u) {
        return false;
    }

    uint32_t n_int, num;
    split_n(cfg->rf_hz, &n_int, &num);

    /* Per-frequency-set registers. F2 (R17-R24) gets the same values as F1 (R1-R8),
     * so it doesn't matter which set is selected. */
    const uint16_t r8  = (uint16_t)(cfg->tx_pwr & 0x1Fu);              /* FSK off, synthesizer mode, p.30 */
    const uint16_t r7  = (uint16_t)(((cfg->rx_pwr & 0x1Fu) << 8)
                                    | (1u << 7)                        /* OUTBUF_TX_EN */
                                    | (1u << 6)                        /* OUTBUF_RX_EN: both ports on */
                                    | LF_R4);                          /* p.31 */
    const uint16_t r6  = (uint16_t)((LF_R3 << 13) | (CHDIV2_DIV1 << 10) | (CHDIV1_DIV5 << 8)
                                    | (PFD_DELAY << 5) | MULT_BYPASS); /* p.31 */
    const uint16_t r5  = (uint16_t)((PLL_R << 8) | PLL_R_PRE);         /* p.32 */
    const uint16_t r4  = r4_value(n_int);
    const uint16_t r3  = (uint16_t)(LMX2571_DEN & 0xFFFFu);
    const uint16_t r2  = (uint16_t)(num & 0xFFFFu);
    const uint16_t r1  = r1_value(num);

    const uint16_t cp = (uint16_t)(cfg->cp_current & 0x1Fu);

    unsigned k = 0;
#define W(a, d) do { out[k].addr = (uint8_t)(a); out[k].data = (uint16_t)(d); k++; } while (0)
    W(60, 0xA000u);                         /* "Program A000h", p.18 */
    W(58, 0x8C00u);                         /* "Program 8C00h", p.18 */
    W(53, 0x7806u);                         /* "Program 7806h", p.18 */
    W(47, 0x0000u);                         /* dithering off, p.19 */
    W(46, 0x001Au);                         /* [15:3] = 3h, VCO_SEL POR value, p.19 */
    W(42, 0x0210u);                         /* [15:6] = 8h; external-VCO CP (unused) POR, p.20 */
    W(41, (0x10u << 7) | cp);               /* EXTVCO_CP_IUP POR; CP_IDN, p.20-21 */
    W(40, (cp << 8) | (0u << 6) | 0x1Cu);   /* CP_IUP; CP_GAIN 0 = 1x; [5:0] = 1Ch, p.22 */
    W(39, 0x11F0u | (1u << 3) | (1u << 1) | 1u);  /* SDO_LD_SEL = lock detect, [2:1] = 1h, LD_EN, p.22-23 */
    W(35, ((MULT_WAIT & 0x7FFu) << 3)
          | (1u << 2)                       /* OUTBUF_AUTOMUTE: outputs muted until locked */
          | (1u << 1) | 1u);                /* TX and RX buffers push-pull, p.23 */
    W(34, 0x1000u);                         /* single-ended OSCin, no 50-ohm term, crystal off, FSK off, p.24 */
    W(33, 0x0000u);                         /* FSK_DEV_SPI_FAST, unused */
    for (unsigned r = 32; r >= 25; r--) {
        W(r, 0x0000u);                      /* FSK_DEVx_F2, unused */
    }
    W(24, r8);
    W(23, r7);
    W(22, r6);
    W(21, r5);
    W(20, r4);
    W(19, r3);
    W(18, r2);
    W(17, r1);
    for (unsigned r = 16; r >= 9; r--) {
        W(r, 0x0000u);                      /* FSK_DEVx_F1, unused */
    }
    W(8, r8);
    W(7, r7);
    W(6, r6);
    W(5, r5);
    W(4, r4);
    W(3, r3);
    W(2, r2);
    W(1, r1);
    /* RXTX_CTRL = 0, F1F2_MODE = 0, F1F2_SEL = 0 (F1), register control. Starts calibration. */
    W(0, R0_BASE | R0_FCAL_EN);
#undef W
    return k == LMX2571_INIT_WRITES;
}

// builds just the 4 writes needed to change freq returns false if the freq is out of range
bool lmx2571_build_freq(uint32_t rf_hz, lmx2571_write_t out[LMX2571_FREQ_WRITES])
{
    if (!in_range(rf_hz)) {
        return false;
    }
    uint32_t n_int, num;
    split_n(rf_hz, &n_int, &num);

    out[0] = (lmx2571_write_t){4, r4_value(n_int)};
    out[1] = (lmx2571_write_t){2, (uint16_t)(num & 0xFFFFu)};
    out[2] = (lmx2571_write_t){1, r1_value(num)};
    out[3] = (lmx2571_write_t){0, R0_BASE | R0_FCAL_EN};
    return true;
}

// does the math backwards to get the exact output freq from the divider values (the tests use this to check our numbers)
double lmx2571_out_hz(uint32_t n_int, uint32_t num)
{
    const double f_pd = (double)LMX2571_OSCIN_HZ * MULT_BYPASS / (PLL_R_PRE * PLL_R);
    const double n = (double)n_int + (double)num / (double)LMX2571_DEN;
    const double f_vco = f_pd * 2.0 * n;            /* prescaler 2 */
    return f_vco / 5.0;                             /* CHDIV1 5 x CHDIV2 1 */
}
