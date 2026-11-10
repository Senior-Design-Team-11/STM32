/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32f7xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define USER_BTN_Pin GPIO_PIN_13
#define USER_BTN_GPIO_Port GPIOC
#define PLL_LOCK_Pin GPIO_PIN_0
#define PLL_LOCK_GPIO_Port GPIOC
#define ADC_SDOB_Pin GPIO_PIN_6
#define ADC_SDOB_GPIO_Port GPIOE
#define CHG_STAT_Pin GPIO_PIN_7
#define CHG_STAT_GPIO_Port GPIOE
#define PWR_GOOD_Pin GPIO_PIN_8
#define PWR_GOOD_GPIO_Port GPIOE
#define PA_EN_Pin GPIO_PIN_9
#define PA_EN_GPIO_Port GPIOE
#define PA_VEN_Pin GPIO_PIN_11
#define PA_VEN_GPIO_Port GPIOE
#define DBG_LED1_Pin GPIO_PIN_13
#define DBG_LED1_GPIO_Port GPIOE
#define DBG_LED2_Pin GPIO_PIN_14
#define DBG_LED2_GPIO_Port GPIOE
#define PLL_CE_Pin GPIO_PIN_12
#define PLL_CE_GPIO_Port GPIOF
#define STATUS_LED_Pin GPIO_PIN_14
#define STATUS_LED_GPIO_Port GPIOB
#define MCO_Pin GPIO_PIN_0
#define MCO_GPIO_Port GPIOH
#define STLK_RX_Pin GPIO_PIN_8
#define STLK_RX_GPIO_Port GPIOD
#define STLK_TX_Pin GPIO_PIN_9
#define STLK_TX_GPIO_Port GPIOD
#define TFT_CS_Pin GPIO_PIN_14
#define TFT_CS_GPIO_Port GPIOD
#define TFT_DC_Pin GPIO_PIN_15
#define TFT_DC_GPIO_Port GPIOD
#define TMS_Pin GPIO_PIN_13
#define TMS_GPIO_Port GPIOA
#define TCK_Pin GPIO_PIN_14
#define TCK_GPIO_Port GPIOA
#define ADC_CS_Pin GPIO_PIN_15
#define ADC_CS_GPIO_Port GPIOA
#define PLL_LE_Pin GPIO_PIN_4
#define PLL_LE_GPIO_Port GPIOD
#define TX_ATT_LE_Pin GPIO_PIN_5
#define TX_ATT_LE_GPIO_Port GPIOD
#define TX_DSA_LE_Pin GPIO_PIN_6
#define TX_DSA_LE_GPIO_Port GPIOD

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
