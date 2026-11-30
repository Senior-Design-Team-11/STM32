/*
 * rf/lmx2571_regs.c: LMX2571 register values for the 40 MHz reference.
 * Hand-checked values for 915 MHz are in the comments.
 */
#include "lmx2571_regs.h"
#include "ctrlf_params.h"
#include "unit.h"

static const lmx2571_write_t *find(const lmx2571_write_t *w, unsigned n, uint8_t addr)
{
    for (unsigned k = 0; k < n; k++) {
        if (w[k].addr == addr) {
            return &w[k];
        }
    }
    return 0;
}

static uint16_t reg(const lmx2571_write_t *w, unsigned n, uint8_t addr)
{
    const lmx2571_write_t *p = find(w, n, addr);
    CHECK(p != 0);
    return p ? p->data : 0xFFFFu;
}

static void test_915mhz_by_hand(void)
{
    lmx2571_cfg_t cfg;
    lmx2571_write_t w[LMX2571_INIT_WRITES];
    lmx2571_default_cfg(&cfg, 915000000u);
    CHECK(lmx2571_build_init(&cfg, w));

    /* 915 MHz / 16 MHz = 57.1875 -> Nint 57 (0x39), NUM 3,000,000 (0x2DC6C0), DEN 16,000,000 (0xF42400) */
    CHECK_EQ_INT(reg(w, LMX2571_INIT_WRITES, 4), 0x3039);   /* prescaler /2, 3rd order, N = 57 */
    CHECK_EQ_INT(reg(w, LMX2571_INIT_WRITES, 3), 0x2400);   /* DEN[15:0] */
    CHECK_EQ_INT(reg(w, LMX2571_INIT_WRITES, 2), 0xC6C0);   /* NUM[15:0] */
    CHECK_EQ_INT(reg(w, LMX2571_INIT_WRITES, 1), 0xF42D);   /* DEN[23:16], NUM[23:16] */
    CHECK_EQ_INT(reg(w, LMX2571_INIT_WRITES, 6), 0x8181);   /* LF_R3 800R, /5 /1, PFD_DELAY 4, MULT bypass */
    CHECK_EQ_INT(reg(w, LMX2571_INIT_WRITES, 7), 0x10C4);   /* RX pwr 16, TX+RX on, LF_R4 800R */
    CHECK_EQ_INT(reg(w, LMX2571_INIT_WRITES, 5), 0x0101);
    CHECK_EQ_INT(reg(w, LMX2571_INIT_WRITES, 39), 0x11FB);  /* MUXout = lock detect */
    CHECK_EQ_INT(reg(w, LMX2571_INIT_WRITES, 35), 0x1907);  /* MULT_WAIT 800, automute, push-pull */
    CHECK_EQ_INT(reg(w, LMX2571_INIT_WRITES, 40), 0x081C);  /* CP_IUP 8 */
    CHECK_EQ_INT(reg(w, LMX2571_INIT_WRITES, 41), 0x0808);  /* CP_IDN 8 */
    /* F2 copy matches F1 */
    CHECK_EQ_INT(reg(w, LMX2571_INIT_WRITES, 20), 0x3039);
    CHECK_EQ_INT(reg(w, LMX2571_INIT_WRITES, 17), 0xF42D);
    CHECK_EQ_INT(reg(w, LMX2571_INIT_WRITES, 23), 0x10C4);

    /* Wire word for R0 = 0x000003 */
    CHECK_EQ_INT((int)lmx2571_word(w[LMX2571_INIT_WRITES - 1]), 0x000003);
}

static void test_write_order(void)
{
    lmx2571_cfg_t cfg;
    lmx2571_write_t w[LMX2571_INIT_WRITES];
    lmx2571_default_cfg(&cfg, 915000000u);
    CHECK(lmx2571_build_init(&cfg, w));

    /* Datasheet 7.5.1: R60, R58, R53, ... descending ... R1, then R0 last. */
    CHECK_EQ_INT(w[0].addr, 60);
    CHECK_EQ_INT(w[1].addr, 58);
    CHECK_EQ_INT(w[2].addr, 53);
    CHECK_EQ_INT(w[LMX2571_INIT_WRITES - 1].addr, 0);
    for (unsigned k = 1; k < LMX2571_INIT_WRITES; k++) {
        CHECK(w[k].addr < w[k - 1].addr);
    }
    /* every register R0..R35 present once, plus the fixed high ones */
    for (uint8_t a = 0; a <= 35; a++) {
        if (a == 35 || a <= 34) {
            CHECK(find(w, LMX2571_INIT_WRITES, a) != 0);
        }
    }
}

static void test_every_channel_exact(void)
{
    for (uint32_t ch = 0; ch < CTRLF_NUM_CHANNELS; ch++) {
        const uint32_t f = CTRLF_CH0_HZ + ch * CTRLF_CH_SPACING_HZ;
        lmx2571_write_t w[LMX2571_FREQ_WRITES];
        CHECK(lmx2571_build_freq(f, w));
        const uint32_t n_int = w[0].data & 0xFFFu;
        const uint32_t num = ((uint32_t)(w[2].data & 0xFFu) << 16) | w[1].data;
        CHECK_NEAR(lmx2571_out_hz(n_int, num), (double)f, 1e-3);
        /* VCO = 5 x f must stay inside 4300..5376 MHz (datasheet p.6) */
        CHECK((double)f * 5.0 >= 4300e6 && (double)f * 5.0 <= 5376e6);
        CHECK_EQ_INT(w[3].addr, 0);
        CHECK_EQ_INT(w[3].data, 0x0003);
    }
}

static void test_rejects_out_of_band(void)
{
    lmx2571_cfg_t cfg;
    lmx2571_write_t w[LMX2571_INIT_WRITES];
    lmx2571_write_t f[LMX2571_FREQ_WRITES];
    lmx2571_default_cfg(&cfg, 901999999u);
    CHECK(!lmx2571_build_init(&cfg, w));
    lmx2571_default_cfg(&cfg, 928000001u);
    CHECK(!lmx2571_build_init(&cfg, w));
    CHECK(!lmx2571_build_freq(2400000000u, f));
    lmx2571_default_cfg(&cfg, 915000000u);
    cfg.cp_current = 0;
    CHECK(!lmx2571_build_init(&cfg, w));
}

int main(void)
{
    RUN(test_915mhz_by_hand);
    RUN(test_write_order);
    RUN(test_every_channel_exact);
    RUN(test_rejects_out_of_band);
    return UNIT_SUMMARY();
}
