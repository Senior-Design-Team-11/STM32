#ifndef SCANNER_HW_H
#define SCANNER_HW_H

/*
 * Scanner hardware support that CubeMX does not manage:
 *   - DMA streams for SPI2 (AD7380 I/Q ADC)
 *   - TIM2: ADC sample-rate tick
 *   - TIM6: downlink (scanner -> tag) Manchester chip clock
 *
 * Kept outside the generated files so regenerating from the .ioc
 * never overwrites it. Call ScannerHW_Init() once after the MX_*_Init()
 * calls in main().
 */

#include "main.h"

/* ---- Timing defaults -------------------------------------------------- */

/* Timer kernel clock: APB1 = 54 MHz with a /4 prescaler, so timers run at 2x = 108 MHz */
#define SCANNER_HW_TIM_CLK_HZ        108000000u

/* AD7380 per-channel sample rate actually used by the hardware captures (rf_test, locate).
 * The design value is CTRLF_ADC_RATE_HZ (500 kS/s), but on the board every sample overran
 * its 2 us slot (measured 2388 ns per frame before the I-cache fix, and still all late
 * after it: the SPI2 frame looks slower than the intended 27 MHz). 3 us per sample
 * (108 MHz / 324) leaves margin; the tag tone is 2.1 kHz, so this is still plenty.
 * Capture headers record this rate, so tools/replay.c and the DSP use the right value.
 * TODO: scope SCLK on the AD7380; if it really is 27 MHz, go back to 500 kS/s. */
#define SCANNER_HW_ADC_RATE_HZ       333333u

/* Downlink: 10 kbit/s Manchester = 20 k chips/s */
#define SCANNER_HW_DOWNLINK_BPS      10000u
#define SCANNER_HW_DOWNLINK_CHIP_HZ  (2u * SCANNER_HW_DOWNLINK_BPS)

/* ---- User button polarity --------------------------------------------- */
/* Nucleo-F746ZG: B1 is active HIGH. Scanner PCB: SW1 to GND with a 10k pull-up, so active LOW. */
#ifndef SCANNER_HW_BOARD_PCB
#define USER_BTN_ACTIVE_LEVEL  GPIO_PIN_SET
#else
#define USER_BTN_ACTIVE_LEVEL  GPIO_PIN_RESET
#endif

extern DMA_HandleTypeDef hdma_spi2_rx;
extern DMA_HandleTypeDef hdma_spi2_tx;

/* Set up DMA for SPI2 and configure TIM2/TIM6 (stopped). */
HAL_StatusTypeDef ScannerHW_Init(void);

/* Start or stop the ADC sample tick at rate_hz (TIM2, 32-bit). Returns HAL_ERROR if rate is invalid. */
HAL_StatusTypeDef ScannerHW_SampleTimerStart(uint32_t rate_hz);
void ScannerHW_SampleTimerStop(void);

/* Start or stop the downlink chip clock at chip_hz (TIM6, 16-bit). */
HAL_StatusTypeDef ScannerHW_ChipTimerStart(uint32_t chip_hz);
void ScannerHW_ChipTimerStop(void);

/* Called from the timer interrupts. Weak no-ops by default; override in the RF/acquisition code. */
void ScannerHW_OnSampleTick(void);
void ScannerHW_OnChipTick(void);

/* Read the user button with the board's polarity applied (1 = pressed). */
static inline uint8_t ScannerHW_UserButtonPressed(void)
{
    return HAL_GPIO_ReadPin(USER_BTN_GPIO_Port, USER_BTN_Pin) == USER_BTN_ACTIVE_LEVEL;
}

/* PLL lock from LMX2571 MUXOUT (1 = locked, assuming MUXOUT is configured as lock detect). */
static inline uint8_t ScannerHW_PllLocked(void)
{
    return HAL_GPIO_ReadPin(PLL_LOCK_GPIO_Port, PLL_LOCK_Pin) == GPIO_PIN_SET;
}

/* ---- Emergency RF shutdown --------------------------------------------
 * Drive one pin low and make it an output, using registers only. The pin is
 * set low before switching to output mode, so it never glitches high. Also
 * enables the port clock, so it works even if the fault happened before
 * MX_GPIO_Init() ran.
 */
static inline __attribute__((always_inline)) void ScannerHW_ForcePinLow(GPIO_TypeDef *port, uint16_t pin)
{
    const uint32_t port_index = ((uint32_t)port - GPIOA_BASE) / (GPIOB_BASE - GPIOA_BASE);
    const uint32_t n = (uint32_t)__builtin_ctz(pin);

    RCC->AHB1ENR |= (1u << port_index);
    (void)RCC->AHB1ENR;                                   /* let the clock enable take effect */
    port->BSRR  = (uint32_t)pin << 16;                    /* output latch low */
    port->MODER = (port->MODER & ~(3u << (2u * n))) | (1u << (2u * n));   /* general-purpose output */
}

/*
 * Turn the transmitter off right now: amplifier bias, then amplifier supply,
 * then the synthesizer. Register-only and inline, so it is safe to call
 * first thing in any fault handler, even with a broken stack or HAL state.
 */
static inline __attribute__((always_inline)) void ScannerHW_RfEmergencyOff(void)
{
    ScannerHW_ForcePinLow(PA_VEN_GPIO_Port, PA_VEN_Pin);
    ScannerHW_ForcePinLow(PA_EN_GPIO_Port,  PA_EN_Pin);
    ScannerHW_ForcePinLow(PLL_CE_GPIO_Port, PLL_CE_Pin);
}

/* Blink pattern for ScannerHW_FaultHalt(): which kind of stop happened. */
typedef enum {
    SCANNER_HALT_ERROR = 0,   /* Error_Handler(): slow blink */
    SCANNER_HALT_FAULT = 1    /* CPU fault (HardFault, BusFault, ...): fast blink */
} ScannerHW_HaltReason;

/*
 * Stop for good: RF off, interrupts off, then blink DBG_LED1 forever.
 * Doesn't use HAL_Delay (SysTick can't run inside a fault handler).
 */
void ScannerHW_FaultHalt(ScannerHW_HaltReason reason) __attribute__((noreturn));

#endif
