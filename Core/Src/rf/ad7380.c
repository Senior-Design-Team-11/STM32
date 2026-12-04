/* The sampling loop has 2 us per sample; the Debug build's -O0 is too slow for that
 * (every sample overran). Optimize just this file. */
#pragma GCC optimize("O3")

#include "ad7380.h"
#include "scanner_hw.h"

extern SPI_HandleTypeDef hspi2;

/* ---- Register commands (datasheet p.27-29) -------------------------------
 * 16-bit word: D15 = WR (1 = write), D14:D12 = register address, D11:D0 = data.
 * WR = 0 with address 0 is a no-op. */
#define AD7380_WR               0x8000u
#define AD7380_ADDR(a)          ((uint16_t)((a) << 12))
#define AD7380_REG_CONFIG1      1u
#define AD7380_REG_CONFIG2      2u
#define AD7380_NOP              0x0000u

#define CONFIG2_SDO_1WIRE       0x0100u     /* bit 8: conversion data on SDOA only */
#define CONFIG2_HARD_RESET      0x00FFu     /* RESET[7:0] = 0xFF */
/* CONFIG1 = 0: no oversampling, no CRC, normal resolution, REFSEL 0 = internal
 * 2.5 V reference, PMODE 0 = normal power. */
#define CONFIG1_VALUE           0x0000u

#define REF_SETTLE_MS           20u         /* tSTARTUP: 11 ms to 1% with internal ref (p.6) */

static uint16_t s_readback;
static uint32_t s_ns_per_sample;

/* ---- Low-level SPI2 access (registers, so a sample fits in 2 us) --------- */

// chip select pins written straight to the register cuz the hal is too slow for 2us per sample
static inline void cs_low(void)  { ADC_CS_GPIO_Port->BSRR = (uint32_t)ADC_CS_Pin << 16; }
static inline void cs_high(void) { ADC_CS_GPIO_Port->BSRR = ADC_CS_Pin; }

// drops a 16 bit word into the spi transmit fifo
static inline void spi_put(uint16_t v) { *(volatile uint16_t *)&SPI2->DR = v; }

// waits for a 16 bit word to come back on spi and returns it
static inline uint16_t spi_get(void)
{
    while (!(SPI2->SR & SPI_SR_RXNE)) {
    }
    return *(volatile uint16_t *)&SPI2->DR;
}

// throws away anything leftover in the spi receive fifo so we dont read old data
static void spi_flush_rx(void)
{
    while (SPI2->SR & SPI_SR_RXNE) {
        (void)*(volatile uint16_t *)&SPI2->DR;
    }
}

// one 16 clock frame used for register writes and read requests returns what came back
static uint16_t frame16(uint16_t sdi)
{
    cs_low();
    spi_put(sdi);
    const uint16_t a = spi_get();
    cs_high();
    return a;
}

// one 32 clock frame this is a single sample first word is adc A (Q) then adc B (I)
static inline void frame32(uint16_t *a, uint16_t *b)
{
    cs_low();
    spi_put(AD7380_NOP);         /* both words go into the 32-bit TX FIFO at once */
    spi_put(AD7380_NOP);
    *a = spi_get();
    *b = spi_get();
    cs_high();
}

// puts spi2 in the mode the adc wants and turns it on so the clock idles high before we start
static HAL_StatusTypeDef spi_setup(void)
{
    if (hspi2.Init.CLKPolarity != SPI_POLARITY_HIGH || hspi2.Init.CLKPhase != SPI_PHASE_1EDGE) {
        hspi2.Init.CLKPolarity = SPI_POLARITY_HIGH;
        hspi2.Init.CLKPhase = SPI_PHASE_1EDGE;
        if (HAL_SPI_Init(&hspi2) != HAL_OK) {
            return HAL_ERROR;
        }
    }
    __HAL_SPI_ENABLE(&hspi2);
    spi_flush_rx();
    return HAL_OK;
}

// resets the adc sets internal reference and 1 wire mode waits for the reference to settle
// then reads the config back to make sure the adc is actually there
HAL_StatusTypeDef Ad7380_Init(void)
{
    cs_high();
    if (spi_setup() != HAL_OK) {
        return HAL_ERROR;
    }

    /* Hard reset: registers to defaults (2-wire mode), reference buffer restarted. */
    (void)frame16(AD7380_WR | AD7380_ADDR(AD7380_REG_CONFIG2) | CONFIG2_HARD_RESET);
    HAL_Delay(2);                                     /* tRESET is 800 ns */

    (void)frame16(AD7380_WR | AD7380_ADDR(AD7380_REG_CONFIG1) | CONFIG1_VALUE);
    (void)frame16(AD7380_WR | AD7380_ADDR(AD7380_REG_CONFIG2) | CONFIG2_SDO_1WIRE);
    HAL_Delay(REF_SETTLE_MS);

    /* Read CONFIGURATION2 back: request it, and it comes out on SDOA in the next frame
     * (datasheet p.24 Figure 41). A missing or unpowered ADC reads 0x0000 or 0xFFFF. */
    (void)frame16(AD7380_ADDR(AD7380_REG_CONFIG2));   /* WR = 0: read request */
    uint16_t a, b;
    frame32(&a, &b);
    s_readback = a;
    return ((a & 0x0FFFu) == CONFIG2_SDO_1WIRE) ? HAL_OK : HAL_ERROR;
}

// what the config readback was during init (for debugging)
uint16_t Ad7380_LastReadback(void)
{
    return s_readback;
}

// how long each sample took on average in the last capture in ns has to stay under the sample period
uint32_t Ad7380_LastNsPerSample(void)
{
    return s_ns_per_sample;
}

// turns on the cpu cycle counter so we can time exactly how long each sample takes
static void cyccnt_start(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->LAR = 0xC5ACCE55u;          /* unlock (needed on Cortex-M7) */
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

// grabs n_pairs of I and Q samples paced by TIM2 with interrupts off the whole time so nothing messes up timing
// returns how many samples were late 0 means the capture is good
uint32_t Ad7380_Capture(int16_t *iq, uint32_t n_pairs, uint32_t rate_hz)
{
    uint32_t late = 0;
    uint32_t busy_cycles = 0;        /* time spent doing frames, not waiting for the tick */
    uint16_t a, b;

    cyccnt_start();
    if (ScannerHW_SampleTimerStart(rate_hz) != HAL_OK) {
        return n_pairs;      /* all "late": bad rate */
    }
    spi_flush_rx();

    const uint32_t primask = __get_PRIMASK();
    __disable_irq();          /* nothing may delay a sample; TIM2 is polled, not interrupt-driven */

    /* One frame to start the first conversion: its data is from before, so throw it away. */
    while (!(TIM2->SR & TIM_SR_UIF)) {
    }
    TIM2->SR = ~TIM_SR_UIF;
    frame32(&a, &b);

    for (uint32_t k = 0; k < n_pairs; k++) {
        while (!(TIM2->SR & TIM_SR_UIF)) {
        }
        TIM2->SR = ~TIM_SR_UIF;
        const uint32_t c0 = DWT->CYCCNT;
        frame32(&a, &b);
        iq[2u * k]      = (int16_t)b;    /* ADC B = I */
        iq[2u * k + 1u] = (int16_t)a;    /* ADC A = Q */
        busy_cycles += DWT->CYCCNT - c0;
        if (TIM2->SR & TIM_SR_UIF) {
            late++;                      /* next tick already happened: this sample overran */
        }
    }

    ScannerHW_SampleTimerStop();
    if (n_pairs > 0u) {
        s_ns_per_sample = (uint32_t)((uint64_t)busy_cycles * 1000000000ull
                                     / ((uint64_t)SystemCoreClock * n_pairs));
    }
    TIM2->SR = ~TIM_SR_UIF;              /* don't leave a pending TIM2 interrupt behind */
    NVIC_ClearPendingIRQ(TIM2_IRQn);
    __set_PRIMASK(primask);
    return late;
}
