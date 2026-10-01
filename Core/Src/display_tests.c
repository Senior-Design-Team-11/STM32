#include "display_tests.h"
#include "ili9341.h"
#include "ft6206.h"
#include <stdio.h>


/* -----------------------------------------------------------
 * Color cycle test: red -> yellow -> green -> blue
 * -----------------------------------------------------------
 */

void DisplayTest_ColorCycle(uint32_t delay_ms)
{
    /* RED */
    ILI9341_FillScreen(ILI9341_RED);
    HAL_Delay(delay_ms);


    /* YELLOW */
    ILI9341_FillScreen(ILI9341_YELLOW);
    HAL_Delay(delay_ms);


    /* GREEN */
    ILI9341_FillScreen(ILI9341_GREEN);
    HAL_Delay(delay_ms);


    /* BLUE */
    ILI9341_FillScreen(ILI9341_BLUE);
    HAL_Delay(delay_ms);
}


/* -----------------------------------------------------------
 * Touch drawing test
 *
 * C version of the Python touch test: touch the screen to
 * draw white lines. Touch positions are also printed over
 * the ST-Link virtual COM port (115200 baud).
 * -----------------------------------------------------------
 */

void DisplayTest_TouchDraw(void)
{
    ILI9341_FillScreen(ILI9341_BLACK);

    /* Put some instructions on the screen */
    ILI9341_DrawString(10, 10, "TOUCH SCREEN TO DRAW", ILI9341_WHITE, 2);

    if (FT6206_Init() != HAL_OK)
    {
        ILI9341_DrawString(10, 40, "TOUCH CONTROLLER NOT FOUND", ILI9341_RED, 2);
        ILI9341_DrawString(10, 60, "CHECK SDA/SCL WIRING", ILI9341_RED, 2);
        printf("Touch controller not found - check SDA/SCL wiring.\r\n");

        while (1)
        {
        }
    }

    printf("Touch drawing test started!\r\n");
    printf("Touch the screen to draw.\r\n");

    int16_t last_x = -1;
    int16_t last_y = -1;

    while (1)
    {
        int16_t x;
        int16_t y;

        if (FT6206_GetScreenTouch(&x, &y))
        {
            if (last_x >= 0 && last_y >= 0)
            {
                /* Draw a line from previous position to current position */
                ILI9341_DrawThickLine(last_x, last_y, x, y, 2, ILI9341_WHITE);
            }
            else
            {
                /* First touch = draw a dot */
                ILI9341_FillCircle(x, y, 3, ILI9341_WHITE);
            }

            last_x = x;
            last_y = y;

            printf("Touch: %d %d\r\n", x, y);
        }
        else
        {
            /* Finger released */
            last_x = -1;
            last_y = -1;
        }

        HAL_Delay(10);
    }
}
