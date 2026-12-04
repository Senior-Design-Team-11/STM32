#include "scanner_hw.h"

extern SPI_HandleTypeDef hspi2;

DMA_HandleTypeDef hdma_spi2_rx;
DMA_HandleTypeDef hdma_spi2_tx;

/* ---- DMA for SPI2 (AD7380) --------------------------------------------
 * STM32F746 request mapping (RM0385 Table 25):
 *   SPI2_RX -> DMA1 Stream 3, Channel 0
 *   SPI2_TX -> DMA1 Stream 4, Channel 0
 * 16-bit frames, so half-word transfers.
 * NOTE: D-cache is currently off. If it is enabled later, DMA buffers must go
 * in a non-cacheable MPU region (or use SCB_InvalidateDCache_by_Addr).
 */
// sets up the 2 dma channels for spi2 (the adc) so data can move without the cpu
static HAL_StatusTypeDef init_spi2_dma(void)
{
    __HAL_RCC_DMA1_CLK_ENABLE();

    hdma_spi2_rx.Instance                 = DMA1_Stream3;
    hdma_spi2_rx.Init.Channel             = DMA_CHANNEL_0;
    hdma_spi2_rx.Init.Direction           = DMA_PERIPH_TO_MEMORY;
    hdma_spi2_rx.Init.PeriphInc           = DMA_PINC_DISABLE;
    hdma_spi2_rx.Init.MemInc              = DMA_MINC_ENABLE;
    hdma_spi2_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    hdma_spi2_rx.Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD;
    hdma_spi2_rx.Init.Mode                = DMA_NORMAL;
    hdma_spi2_rx.Init.Priority            = DMA_PRIORITY_VERY_HIGH;
    hdma_spi2_rx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;
    if (HAL_DMA_Init(&hdma_spi2_rx) != HAL_OK) return HAL_ERROR;
    __HAL_LINKDMA(&hspi2, hdmarx, hdma_spi2_rx);

    hdma_spi2_tx.Instance                 = DMA1_Stream4;
    hdma_spi2_tx.Init.Channel             = DMA_CHANNEL_0;
    hdma_spi2_tx.Init.Direction           = DMA_MEMORY_TO_PERIPH;
    hdma_spi2_tx.Init.PeriphInc           = DMA_PINC_DISABLE;
    hdma_spi2_tx.Init.MemInc              = DMA_MINC_ENABLE;
    hdma_spi2_tx.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    hdma_spi2_tx.Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD;
    hdma_spi2_tx.Init.Mode                = DMA_NORMAL;
    hdma_spi2_tx.Init.Priority            = DMA_PRIORITY_HIGH;
    hdma_spi2_tx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;
    if (HAL_DMA_Init(&hdma_spi2_tx) != HAL_OK) return HAL_ERROR;
    __HAL_LINKDMA(&hspi2, hdmatx, hdma_spi2_tx);

    HAL_NVIC_SetPriority(DMA1_Stream3_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(DMA1_Stream3_IRQn);
    HAL_NVIC_SetPriority(DMA1_Stream4_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(DMA1_Stream4_IRQn);
    return HAL_OK;
}

// interrupt handlers for those dma channels they just pass it to the hal
void DMA1_Stream3_IRQHandler(void) { HAL_DMA_IRQHandler(&hdma_spi2_rx); }
void DMA1_Stream4_IRQHandler(void) { HAL_DMA_IRQHandler(&hdma_spi2_tx); }

/* ---- Timers (register level; the HAL TIM driver isn't in this project) ----
 * TIM2: 32-bit general purpose, APB1 timer clock 108 MHz -> ADC sample tick.
 *       PA15 (ADC_CS) is also TIM2_CH1 (AF1), so later CS can be generated in
 *       hardware by this same timer for jitter-free sampling.
 * TIM6: 16-bit basic timer -> downlink Manchester chip clock.
 */
// sets up TIM2 and TIM6 but leaves them stopped
static void init_timers(void)
{
    __HAL_RCC_TIM2_CLK_ENABLE();
    TIM2->CR1  = 0;                 /* stopped, upcounting */
    TIM2->PSC  = 0;
    TIM2->DIER = TIM_DIER_UIE;
    HAL_NVIC_SetPriority(TIM2_IRQn, 0, 0);          /* sampling = highest priority */
    HAL_NVIC_EnableIRQ(TIM2_IRQn);

    __HAL_RCC_TIM6_CLK_ENABLE();
    TIM6->CR1  = 0;
    TIM6->PSC  = 0;
    TIM6->DIER = TIM_DIER_UIE;
    HAL_NVIC_SetPriority(TIM6_DAC_IRQn, 2, 0);
    HAL_NVIC_EnableIRQ(TIM6_DAC_IRQn);
}

// starts a timer ticking at rate_hz returns an error if that rate cant be made
static HAL_StatusTypeDef start_timer(TIM_TypeDef *tim, uint32_t rate_hz, uint32_t max_arr)
{
    if (rate_hz == 0 || rate_hz > SCANNER_HW_TIM_CLK_HZ) return HAL_ERROR;
    uint32_t arr = SCANNER_HW_TIM_CLK_HZ / rate_hz - 1u;
    if (arr == 0 || arr > max_arr) return HAL_ERROR;
    tim->CR1 &= ~TIM_CR1_CEN;
    tim->ARR  = arr;
    tim->CNT  = 0;
    tim->EGR  = TIM_EGR_UG;         /* load ARR/PSC */
    tim->SR   = 0;                  /* clear the update flag UG just set */
    tim->CR1 |= TIM_CR1_ARPE | TIM_CR1_CEN;
    return HAL_OK;
}

// start and stop the adc sample tick (TIM2)
HAL_StatusTypeDef ScannerHW_SampleTimerStart(uint32_t rate_hz) { return start_timer(TIM2, rate_hz, 0xFFFFFFFFu); }
void ScannerHW_SampleTimerStop(void) { TIM2->CR1 &= ~TIM_CR1_CEN; }

// start and stop the downlink chip clock (TIM6) the am burst uses this to time each flip
HAL_StatusTypeDef ScannerHW_ChipTimerStart(uint32_t chip_hz) { return start_timer(TIM6, chip_hz, 0xFFFFu); }
void ScannerHW_ChipTimerStop(void) { TIM6->CR1 &= ~TIM_CR1_CEN; }

// empty by default other code can override these to do something on each tick
__weak void ScannerHW_OnSampleTick(void) {}
__weak void ScannerHW_OnChipTick(void) {}

// TIM2 and TIM6 interrupt handlers clear the flag and call the tick functions above
void TIM2_IRQHandler(void)
{
    if (TIM2->SR & TIM_SR_UIF) { TIM2->SR = ~TIM_SR_UIF; ScannerHW_OnSampleTick(); }
}

void TIM6_DAC_IRQHandler(void)
{
    if (TIM6->SR & TIM_SR_UIF) { TIM6->SR = ~TIM_SR_UIF; ScannerHW_OnChipTick(); }
}

// used when something goes really wrong rf off first then freeze and blink LED1 forever (fast for a crash)
void ScannerHW_FaultHalt(ScannerHW_HaltReason reason)
{
    ScannerHW_RfEmergencyOff();
    __disable_irq();

    /* Rough busy-wait: the CPU may be at 16 or 216 MHz here, so the rate varies. */
    const uint32_t half_period = (reason == SCANNER_HALT_FAULT) ? 400000u : 2000000u;
    ScannerHW_ForcePinLow(DBG_LED1_GPIO_Port, DBG_LED1_Pin);
    for (;;) {
        DBG_LED1_GPIO_Port->ODR ^= DBG_LED1_Pin;
        for (volatile uint32_t i = 0; i < half_period; i++) { }
    }
}

// runs once at boot forces all rf stuff off first just in case then sets up dma and timers
HAL_StatusTypeDef ScannerHW_Init(void)
{
    /* RF safe state, regardless of what ran before: PA off, PLL disabled, latches idle, ADC deselected */
    HAL_GPIO_WritePin(PA_VEN_GPIO_Port, PA_VEN_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(PA_EN_GPIO_Port,  PA_EN_Pin,  GPIO_PIN_RESET);
    HAL_GPIO_WritePin(PLL_CE_GPIO_Port, PLL_CE_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(ADC_CS_GPIO_Port, ADC_CS_Pin, GPIO_PIN_SET);

    if (init_spi2_dma() != HAL_OK) return HAL_ERROR;
    init_timers();
    return HAL_OK;
}
