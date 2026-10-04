#include "pointfinder.h"
#include "bno055.h"
#include "scanner.h"
#include <stdio.h>
#include <stdlib.h>


/* 1 if the BNO055 started successfully */
static uint8_t imuReady = 0;

/* HAL_GetTick() value of the last arrow update */
static uint32_t lastUpdate = 0;

/* Last arrow angle sent to the screen, -1 = none yet */
static int16_t lastArrow = -1;


/* -----------------------------------------------------------
 * Start the IMU
 * -----------------------------------------------------------
 */

HAL_StatusTypeDef PointFinder_Init(void)
{
    if (BNO055_Init() != HAL_OK)
    {
        printf("PointFinder: BNO055 not found - arrow will not move.\r\n");
        imuReady = 0;
        return HAL_ERROR;
    }

    printf("PointFinder: BNO055 started.\r\n");
    imuReady = 1;
    return HAL_OK;
}


/* -----------------------------------------------------------
 * Point the arrow at the item
 * -----------------------------------------------------------
 */

void PointFinder_Update(void)
{
    if (!imuReady)
    {
        return;
    }

    /* Only update every POINTFINDER_UPDATE_MS */
    if (HAL_GetTick() - lastUpdate < POINTFINDER_UPDATE_MS)
    {
        return;
    }

    lastUpdate = HAL_GetTick();

    BNO055_Euler euler;

    if (BNO055_GetEuler(&euler) != HAL_OK)
    {
        return;
    }

    /*
     * Arrow angle = direction to the item - direction the
     * device is facing. As the device turns right, the arrow
     * turns left by the same amount, so it keeps pointing at
     * the item.
     */
    int16_t arrow = (int16_t)(POINTFINDER_TEST_BEARING - euler.heading);

    /* Wrap into 0..359 (e.g. -30 becomes 330) */
    arrow = ((arrow % 360) + 360) % 360;

    /*
     * Skip tiny changes so the arrow doesn't flicker from
     * sensor noise. The difference is wrapped into -180..179
     * so 359 -> 1 counts as a change of 2, not 358.
     */
    if (lastArrow >= 0)
    {
        int16_t change = ((arrow - lastArrow + 540) % 360) - 180;

        if (abs(change) < 2)
        {
            return;
        }
    }

    lastArrow = arrow;

    /*
     * Distance and signal are placeholders until the
     * locating hardware is added.
     */
    Scanner_SetFindingInfo(arrow, 23, 80);
}
