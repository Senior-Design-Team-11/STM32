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
#define ILI9341_CYAN       0x07FF
#define ILI9341_ORANGE     0xFD20
#define ILI9341_DARKGREEN  0x03E0
#define ILI9341_NAVY       0x000F
#define ILI9341_DARKGRAY   0x4208
#define ILI9341_LIGHTGRAY  0xC618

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
void ILI9341_FillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
void ILI9341_DrawPixel(int16_t x, int16_t y, uint16_t color);
void ILI9341_FillCircle(int16_t x0, int16_t y0, int16_t r, uint16_t color);
void ILI9341_DrawThickLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                           int16_t r, uint16_t color);
void ILI9341_DrawImage(int16_t x, int16_t y, int16_t w, int16_t h,
                       const uint16_t *pixels);
void ILI9341_DrawString(int16_t x, int16_t y, const char *text,
                        uint16_t color, uint8_t scale);

#endif