#ifndef ILI9341_H
#define ILI9341_H

#include "main.h"
#include "stm32f7xx_hal_spi.h"

/* Screen dimensions */
#define ILI9341_WIDTH   320
#define ILI9341_HEIGHT  240

/* RGB565 colors */
#define ILI9341_BLACK   0x0000
#define ILI9341_WHITE   0xFFFF
#define ILI9341_RED     0xF800
#define ILI9341_GREEN   0x07E0
#define ILI9341_BLUE    0x001F
#define ILI9341_YELLOW  0xFFE0

/* ILI9341 commands */
#define ILI9341_SWRESET 0x01
#define ILI9341_SLPOUT  0x11
#define ILI9341_DISPON  0x29
#define ILI9341_CASET   0x2A
#define ILI9341_PASET   0x2B
#define ILI9341_RAMWR   0x2C
#define ILI9341_MADCTL  0x36
#define ILI9341_PIXFMT  0x3A

void ILI9341_Init(void);
void ILI9341_FillScreen(uint16_t color);

#endif