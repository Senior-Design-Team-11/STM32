#include "stm32u0xx.h"
#include "bench_link.h"

/* First three words are the host command interface. Modes 0/1/2 = quiet/pilot/ID. */
volatile struct {
    uint32_t magic, mode, requested_id, ticks, edges, pb4, vdd_mv, min_mv, max_mv;
    uint32_t adc_raw, errors, frames, active_id, revision;
    uint32_t window_count, rises[32];
} tag_diag = { .magic = 0x54444731, .mode = 1, .requested_id = 101, .revision = 1 };

enum { TICKS_PER_UNIT = 2048, PIN = 1u << 3 };
static volatile uint32_t high_tone, remaining, segment;
static uint32_t tx_word;
static void next_segment(void)
{
    if (segment == 66) {
        segment = 0;
        ++tag_diag.frames;
    }
    if (!segment) {
        tag_diag.active_id = (uint16_t)tag_diag.requested_id;
        tx_word = (tag_diag.active_id << 16) | id_crc((uint16_t)tag_diag.active_id);
    }
    /* Sync B x4, A x1. Then 32 bits, B x1 or x2 followed by A x1. */
    high_tone = (segment & 1u) == 0;
    unsigned units = 1;
    if (!segment) units = 4;
    else if (high_tone) units += (tx_word >> (31 - (segment - 2)/2)) & 1u;
    remaining = units * TICKS_PER_UNIT;
    ++segment;
}
void SysTick_Handler(void)
{
    static unsigned phase, previous_mode = 99;
    unsigned mode = tag_diag.mode;
    if (mode != previous_mode) {
        segment = remaining = high_tone = phase = 0;
        previous_mode = mode;
    }
    static uint32_t previous_pb4, sample_count, rises;
    tag_diag.pb4 = (GPIOB->IDR >> 4) & 1u;
    if (tag_diag.pb4 && !previous_pb4) { ++rises; ++tag_diag.edges; }
    previous_pb4 = tag_diag.pb4;
    if (++sample_count == 1280) {
        tag_diag.rises[tag_diag.window_count % 32] = rises;
        ++tag_diag.window_count;
        sample_count = rises = 0;
    }
    ++tag_diag.ticks;
    if (mode != 1 && mode != 2) { GPIOB->BRR = PIN; return; }
    if (mode == 2) {
        if (!remaining) next_segment();
        --remaining;
    }
    unsigned period = mode == 2 && high_tone ? 4 : 6;
    if (++phase >= period) phase = 0;
    GPIOB->BSRR = phase < 2 ? PIN : PIN << 16;
}
static void adc_init(void)
{
    RCC->APBENR2 |= RCC_APBENR2_ADCEN;
    (void)RCC->APBENR2;
    ADC1->CFGR2 = ADC_CFGR2_CKMODE_0;
    ADC1_COMMON->CCR |= ADC_CCR_VREFEN;
    ADC1->CR = ADC_CR_ADVREGEN;
    for (volatile unsigned i=0; i<500; ++i) __NOP();
    ADC1->CR |= ADC_CR_ADCAL;
    unsigned limit = 100000;
    while ((ADC1->CR & ADC_CR_ADCAL) && --limit) {}
    if (!limit) { ++tag_diag.errors; return; }
    for (volatile unsigned i=0; i<32; ++i) __NOP();
    ADC1->SMPR = ADC_SMPR_SMP1;
    ADC1->CHSELR = ADC_CHSELR_CHSEL12;
    ADC1->ISR = ADC_ISR_ADRDY;
    ADC1->CR |= ADC_CR_ADEN;
}
static void read_vdd(void)
{
    if (!(ADC1->ISR & ADC_ISR_ADRDY)) { ++tag_diag.errors; return; }
    ADC1->CR |= ADC_CR_ADSTART;
    unsigned limit = 100000;
    while (!(ADC1->ISR & ADC_ISR_EOC) && --limit) {}
    if (!limit) { ++tag_diag.errors; return; }
    unsigned raw = ADC1->DR;
    unsigned cal = *(const uint16_t *)0x1fff6ea4u;
    if (!raw || !cal || cal > 4095) { ++tag_diag.errors; return; }
    unsigned mv = (3000u * cal + raw/2) / raw;
    tag_diag.adc_raw = raw;
    tag_diag.vdd_mv = mv;
    if (!tag_diag.min_mv || mv < tag_diag.min_mv) tag_diag.min_mv = mv;
    if (mv > tag_diag.max_mv) tag_diag.max_mv = mv;
}
int main(void)
{
    RCC->IOPENR |= RCC_IOPENR_GPIOBEN;
    (void)RCC->IOPENR;
    GPIOB->BRR = PIN;
    GPIOB->MODER = (GPIOB->MODER & ~((3u<<6)|(3u<<8))) | (1u<<6);
    GPIOB->PUPDR &= ~((3u<<6)|(3u<<8));
    /* Poll comparator at 12.8 kHz for the 1 kHz diagnostic envelope. A noisy
     * comparator cannot starve the pilot timer with asynchronous interrupts. */
    adc_init();
    SysTick_Config(312);
    unsigned last_adc=0;
    for (;;) {
        uint32_t now = tag_diag.ticks;
        if (now - last_adc >= 1280) { last_adc = now; read_vdd(); }
    }
}
