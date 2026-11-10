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

/* AD7380 per-channel sample rate. TODO(Max): 500 kS/s (Electrical Overview) vs >= 1 MS/s (RF TIDR 2.2) */
#define SCANNER_HW_ADC_RATE_HZ       500000u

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

#endif
