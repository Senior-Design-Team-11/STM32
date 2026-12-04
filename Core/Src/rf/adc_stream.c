#include "adc_stream.h"
#include "main.h"
#include "scanner_hw.h"

extern SPI_HandleTypeDef hspi2;
extern DMA_HandleTypeDef hdma_spi2_rx;

/* DMA1 can access this linker-placed SRAM1 region. D-cache is disabled. */
int16_t rf_scratch[2*RF_SCRATCH_PAIRS] __attribute__((section(".rf_scratch"), aligned(32)));
static volatile uint32_t sequence, last_irq_ms;
static volatile bool failed;
static bool active;

static void half_done(DMA_HandleTypeDef *dma)
{
    (void)dma;
    __DMB();
    ++sequence;
    last_irq_ms=HAL_GetTick();
}

static void dma_error(DMA_HandleTypeDef *dma)
{
    (void)dma;
    failed=true;
}

/* Timer CC events request a single 16-bit zero written to SPI2->DR. The
 * SPI TX FIFO is two halfwords deep. RX uses a separate SPI RXNE request. */
static void start_writer(DMA_Stream_TypeDef *s)
{
    s->PAR=(uint32_t)&SPI2->DR;
    s->M0AR=(uint32_t)&rf_scratch[4*STREAM_HALF_PAIRS];
    s->NDTR=1;
    s->FCR=0;
    s->CR=DMA_CHANNEL_3|DMA_MEMORY_TO_PERIPH|DMA_PDATAALIGN_HALFWORD|
          DMA_MDATAALIGN_HALFWORD|DMA_CIRCULAR|DMA_PRIORITY_HIGH|DMA_SxCR_EN;
}

void AdStream_Stop(void)
{
    if (!active) return;
    TIM2->DIER=0;
    TIM2->CR1=0;
    DMA1_Stream6->CR &= ~DMA_SxCR_EN;
    DMA1_Stream1->CR &= ~DMA_SxCR_EN;
    uint32_t start=HAL_GetTick();
    while (((DMA1_Stream6->CR|DMA1_Stream1->CR)&DMA_SxCR_EN) && HAL_GetTick()-start<2u) {}
    while ((SPI2->SR & SPI_SR_BSY) && HAL_GetTick()-start<2u) {}
    SPI2->CR2 &= ~SPI_CR2_RXDMAEN;
    (void)HAL_DMA_Abort(&hdma_spi2_rx);
    __HAL_SPI_CLEAR_OVRFLAG(&hspi2);
    /* Preload inactive GPIO level before removing the timer alternate function. */
    ADC_CS_GPIO_Port->BSRR=ADC_CS_Pin;
    MODIFY_REG(GPIOA->MODER,3u<<30,1u<<30);
    TIM2->CCER=0;
    TIM2->CCMR1=TIM2->CCMR2=0;
    TIM2->SR=0;
    NVIC_ClearPendingIRQ(TIM2_IRQn);
    TIM2->DIER=TIM_DIER_UIE;
    hdma_spi2_rx.Init.Mode=DMA_NORMAL;
    (void)HAL_DMA_Init(&hdma_spi2_rx);
    active=false;
}

bool AdStream_Start(void)
{
    if (active || hdma_spi2_rx.Instance!=DMA1_Stream3 || (SCB->CCR & SCB_CCR_DC_Msk)) return false;
    if ((DMA1_Stream1->CR|DMA1_Stream6->CR|DMA1_Stream3->CR)&DMA_SxCR_EN) return false;
    active=true;
    failed=false;
    sequence=0;
    last_irq_ms=HAL_GetTick();
    TIM2->DIER=0;
    TIM2->CR1=0;
    TIM2->PSC=0;
    TIM2->ARR=323; /* 108 MHz / 324 = 333333.33 I/Q pairs/s */
    TIM2->CCR1=270; /* CS low for 2.50 us, high for 0.50 us */
    TIM2->CCR2=32;  /* first 16 SPI clocks at 27 MHz */
    TIM2->CCR3=128; /* second word, plenty of room before CS rises */
    TIM2->CCMR1=6u<<TIM_CCMR1_OC1M_Pos;
    TIM2->CCMR2=0;
    TIM2->CCER=TIM_CCER_CC1E|TIM_CCER_CC1P;
    TIM2->EGR=TIM_EGR_UG;
    TIM2->CNT=323;
    TIM2->SR=0;
    rf_scratch[4*STREAM_HALF_PAIRS]=0;
    __HAL_SPI_CLEAR_OVRFLAG(&hspi2);
    hdma_spi2_rx.Init.Mode=DMA_CIRCULAR;
    if (HAL_DMA_Init(&hdma_spi2_rx)!=HAL_OK) goto error;
    hdma_spi2_rx.XferHalfCpltCallback=half_done;
    hdma_spi2_rx.XferCpltCallback=half_done;
    hdma_spi2_rx.XferErrorCallback=dma_error;
    if (HAL_DMA_Start_IT(&hdma_spi2_rx,(uint32_t)&SPI2->DR,(uint32_t)rf_scratch,4*STREAM_HALF_PAIRS)!=HAL_OK) goto error;
    DMA1->LIFCR=DMA_LIFCR_CFEIF1|DMA_LIFCR_CDMEIF1|DMA_LIFCR_CTEIF1|DMA_LIFCR_CHTIF1|DMA_LIFCR_CTCIF1;
    DMA1->HIFCR=DMA_HIFCR_CFEIF6|DMA_HIFCR_CDMEIF6|DMA_HIFCR_CTEIF6|DMA_HIFCR_CHTIF6|DMA_HIFCR_CTCIF6;
    start_writer(DMA1_Stream6); /* RM0385 DMA1 CH3: TIM2_CH2 */
    start_writer(DMA1_Stream1); /* RM0385 DMA1 CH3: TIM2_CH3 */
    SET_BIT(SPI2->CR2,SPI_CR2_RXDMAEN);
    MODIFY_REG(GPIOA->AFR[1],15u<<28,1u<<28);
    MODIFY_REG(GPIOA->MODER,3u<<30,2u<<30);
    TIM2->DIER=TIM_DIER_CC2DE|TIM_DIER_CC3DE;
    TIM2->CR1=TIM_CR1_CEN;
    return true;
error:
    AdStream_Stop();
    return false;
}

bool AdStream_Active(void) { return active; }
bool AdStream_Fault(void)
{
    return active && (failed || HAL_GetTick()-last_irq_ms>25u || (SPI2->SR & SPI_SR_OVR)
        || (DMA1->LISR & (DMA_LISR_TEIF1|DMA_LISR_DMEIF1))
        || (DMA1->HISR & (DMA_HISR_TEIF6|DMA_HISR_DMEIF6)));
}
uint32_t AdStream_Sequence(void) { return sequence; }
const int16_t *AdStream_Half(uint32_t seq)
{
    return rf_scratch + ((seq&1u) ? 0 : 2*STREAM_HALF_PAIRS);
}
bool AdStream_Stable(uint32_t seq)
{
    __DMB();
    uint32_t left=DMA1_Stream3->NDTR;
    return seq==sequence && left && ((seq&1u) == (left<=2*STREAM_HALF_PAIRS));
}
