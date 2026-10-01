#ifndef FT6206_H
#define FT6206_H

#include "main.h"

/* 7-bit I2C address of the FT6206 capacitive touch controller */
#define FT6206_I2C_ADDR     0x38

/* FT6206 registers */
#define FT6206_REG_TD_STATUS  0x02
#define FT6206_REG_VENDID     0xA8

/*
 * Returns HAL_OK if the touch controller answers on I2C1.
 */
HAL_StatusTypeDef FT6206_Init(void);

/*
 * Read the first touch point.
 *
 * Returns 1 and fills *x, *y with the raw touch position
 * (portrait: x = 0..239, y = 0..319) if the screen is
 * being touched, otherwise returns 0.
 */
uint8_t FT6206_GetTouch(uint16_t *x, uint16_t *y);

/*
 * Same as FT6206_GetTouch, but converted to landscape screen
 * coordinates (x = 0..319, y = 0..239) to match the display.
 */
uint8_t FT6206_GetScreenTouch(int16_t *x, int16_t *y);

#endif
