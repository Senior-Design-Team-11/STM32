#include "display_tests.h"
#include "ili9341.h"
#include "ft6206.h"
#include "bno055.h"
#include <stdio.h>

//no longer in use 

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


/* -----------------------------------------------------------
 * IMU test
 *
 * Prints everything the BNO055 measures over the ST-Link
 * virtual COM port (115200 baud), 5 times a second.
 * -----------------------------------------------------------
 */

void DisplayTest_IMU(void)
{
    printf("\r\n===== BNO055 IMU TEST =====\r\n");
    printf("Starting BNO055...\r\n");

    if (BNO055_Init() != HAL_OK)
    {
        printf("BNO055 NOT FOUND - check SDA/SCL wiring and power.\r\n");

        while (1)
        {
        }
    }

    /*
     * Chip IDs and self-test, to confirm the sensor is healthy
     */
    BNO055_Info info;

    if (BNO055_GetInfo(&info) == HAL_OK)
    {
        printf("Chip ID   0x%02X (expect 0xA0)\r\n", info.chipId);
        printf("Accel ID  0x%02X (expect 0xFB)\r\n", info.accelId);
        printf("Mag ID    0x%02X (expect 0x32)\r\n", info.magId);
        printf("Gyro ID   0x%02X (expect 0x0F)\r\n", info.gyroId);
        printf("SW rev    0x%04X\r\n", info.swRevision);
        printf("Self-test accel %s, mag %s, gyro %s, MCU %s\r\n",
               (info.selfTest & 0x01) ? "PASS" : "FAIL",
               (info.selfTest & 0x02) ? "PASS" : "FAIL",
               (info.selfTest & 0x04) ? "PASS" : "FAIL",
               (info.selfTest & 0x08) ? "PASS" : "FAIL");
        printf("Status %u (5 = fusion running), error %u (0 = none)\r\n",
               info.sysStatus, info.sysError);
    }

    printf("\r\nCalibrate: hold still (gyro), tilt to several angles (accel),\r\n");
    printf("move in a figure-8 (mag). Each goes 0 = none to 3 = full.\r\n\r\n");

    while (1)
    {
        BNO055_Data d;

        if (BNO055_GetAll(&d) != HAL_OK)
        {
            printf("Read failed\r\n");
            HAL_Delay(200);
            continue;
        }

        printf("------------------------------------------------------\r\n");
        printf("Euler     heading %7.2f  roll %7.2f  pitch %7.2f  deg\r\n",
               d.euler.heading, d.euler.roll, d.euler.pitch);
        printf("Quat      w %6.3f  x %6.3f  y %6.3f  z %6.3f\r\n",
               d.quat_w, d.quat_x, d.quat_y, d.quat_z);
        printf("Accel     x %7.2f  y %7.2f  z %7.2f  m/s^2\r\n",
               d.accel.x, d.accel.y, d.accel.z);
        printf("LinAccel  x %7.2f  y %7.2f  z %7.2f  m/s^2\r\n",
               d.linearAccel.x, d.linearAccel.y, d.linearAccel.z);
        printf("Gravity   x %7.2f  y %7.2f  z %7.2f  m/s^2\r\n",
               d.gravity.x, d.gravity.y, d.gravity.z);
        printf("Gyro      x %7.2f  y %7.2f  z %7.2f  deg/s\r\n",
               d.gyro.x, d.gyro.y, d.gyro.z);
        printf("Mag       x %7.2f  y %7.2f  z %7.2f  uT\r\n",
               d.mag.x, d.mag.y, d.mag.z);
        printf("Temp      %d C\r\n", d.temperature);
        printf("Calib     sys %u  gyro %u  accel %u  mag %u\r\n",
               d.calib.system, d.calib.gyro, d.calib.accel, d.calib.mag);

        HAL_Delay(200);
    }
}