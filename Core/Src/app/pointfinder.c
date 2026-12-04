#include "pointfinder.h"
#include "bno055.h"
#include "locate.h"
#include "scanner.h"
#include "scanner_diag.h"
#include <math.h>
#include <stdio.h>


/* 1 if the BNO055 started successfully */
static uint8_t imuReady = 0;

/* HAL_GetTick() value of the last arrow update */
static uint32_t lastUpdate = 0;

/* Last arrow angle sent to the screen, -1 = none yet */
static int16_t lastArrow = -1;

//calculates where the arrow is drawn right now 
static float smoothArrow = 0.0f;

//quick function that converts any degree val over 360 into its 0-360 eq
static float Wrap360(float degrees)
{
    degrees = fmodf(degrees, 360.0f);

    if (degrees < 0.0f)
    {
        degrees += 360.0f;
    }

    return degrees;
}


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
    float bearing=Target_Bearing();
    if (!Scanner_TargetActive() || bearing<0) { lastArrow=-1; return; }
    if (!imuReady)
    {
        return;
    }

    /* While live direction finding runs, it owns the Finding screen arrow. */
    if (Locate_IsActive())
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

    //old logic was calculating the arrow angle but skipping any change that was under 2 degrees (originally this was added because I was afraid it would be too sensitive)
    
    float target = Wrap360(bearing - euler.heading);

    if (lastArrow < 0)
    {
        /* First reading: start the arrow right at the target */
        smoothArrow = target;
    }
    else
    {
        /*
         * Move part of the way toward the target each update, so
         * the arrow glides instead of jumping, and sensor noise
         * gets averaged out. The difference is wrapped into
         * -180..180 so 359 -> 1 turns 2 degrees, not 358 back.
         */
        float change = Wrap360(target - smoothArrow + 180.0f) - 180.0f;

        smoothArrow = Wrap360(smoothArrow + change * POINTFINDER_SMOOTHING);
    }

    /* Round to whole degrees; 360 is the same as 0 */
    int16_t arrow = (int16_t)roundf(smoothArrow) % 360;

    /* Nothing to redraw if the arrow hasn't moved a whole degree */
    if (arrow == lastArrow)
    {
        return;
    }

    lastArrow = arrow;

    Scanner_SetFindingInfo(arrow, 0, 0);
}
