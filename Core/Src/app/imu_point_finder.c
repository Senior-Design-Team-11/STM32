#include "imu_point_finder.h"
#include "ili9341.h"
#include "bno055.h"
#include <math.h>
#include <stdio.h>

#define DEG_TO_RAD    (3.14159265f / 180.0f)
#define RAD_TO_DEG    (180.0f / 3.14159265f)

/* Arrow geometry, in pixels */
#define ARROW_CX      (ILI9341_WIDTH / 2)
#define ARROW_CY      (ILI9341_HEIGHT / 2)
#define ARROW_LEN     80    /* center to tip */
#define ARROW_HEAD    30    /* length of each arrowhead side */
#define ARROW_THICK   3

#define ARROW_COLOR   ILI9341_RED
#define BG_COLOR      ILI9341_BLACK

/*
 * Fixed offset if the BNO055 isn't mounted facing the top of the screen.
 * Find it by pointing the top of the screen north and reading the heading.
 */
#define HEADING_OFFSET  0.0f


/* -----------------------------------------------------------
 * Angle math
 * -----------------------------------------------------------
 */

float IMUPointFinder_GetAngle(PF_Point self, PF_Point target, float heading)
{
    /* Compass direction from self to target, 0 = north, clockwise */
    float bearing = atan2f(target.x - self.x, target.y - self.y) * RAD_TO_DEG;

    /* Relative to the way the screen is facing, kept in 0 to 360 */
    float angle = bearing - (heading + HEADING_OFFSET);
    angle = fmodf(angle, 360.0f);

    if (angle < 0.0f)
    {
        angle += 360.0f;
    }

    return angle;
}


/* -----------------------------------------------------------
 * Drawing
 * -----------------------------------------------------------
 */

/* Point at distance len from the center, in direction angle_deg */
static void PointAt(float angle_deg, float len, int16_t *x, int16_t *y)
{
    float rad = angle_deg * DEG_TO_RAD;

    /* Screen y goes down, so north (up) is -y */
    *x = ARROW_CX + (int16_t)(len * sinf(rad));
    *y = ARROW_CY - (int16_t)(len * cosf(rad));
}

static void DrawArrowAt(float angle_deg, uint16_t color)
{
    int16_t tipX, tipY, tailX, tailY;

    PointAt(angle_deg, ARROW_LEN, &tipX, &tipY);
    PointAt(angle_deg + 180.0f, ARROW_LEN, &tailX, &tailY);

    /* Shaft */
    ILI9341_DrawThickLine(tailX, tailY, tipX, tipY, ARROW_THICK, color);

    /* Arrowhead: two lines going back from the tip at +/-150 degrees */
    float rad = angle_deg * DEG_TO_RAD;

    for (int side = -1; side <= 1; side += 2)
    {
        float headRad = rad + side * 150.0f * DEG_TO_RAD;
        int16_t hx = tipX + (int16_t)(ARROW_HEAD * sinf(headRad));
        int16_t hy = tipY - (int16_t)(ARROW_HEAD * cosf(headRad));

        ILI9341_DrawThickLine(tipX, tipY, hx, hy, ARROW_THICK, color);
    }
}

void IMUPointFinder_DrawArrow(float angle_deg)
{
    static float lastAngle = -1.0f;   /* -1 = nothing drawn yet */

    /* Erase the old arrow by drawing over it in the background color */
    if (lastAngle >= 0.0f)
    {
        DrawArrowAt(lastAngle, BG_COLOR);
    }

    DrawArrowAt(angle_deg, ARROW_COLOR);
    lastAngle = angle_deg;
}


/* -----------------------------------------------------------
 * Main loop
 * -----------------------------------------------------------
 */

void IMUPointFinder_Run(PF_Point self, PF_Point target)
{
    if (BNO055_Init() != HAL_OK)
    {
        printf("BNO055 NOT FOUND - check SDA/SCL wiring and power.\r\n");

        while (1)
        {
        }
    }

    ILI9341_FillScreen(BG_COLOR);

    float lastDrawn = 0.0f;
    int   drawn = 0;     /* 0 until the first arrow is drawn */

    while (1)
    {
        BNO055_Euler e;

        if (BNO055_GetEuler(&e) == HAL_OK)
        {
            float angle = IMUPointFinder_GetAngle(self, target, e.heading);

            /* Shortest difference to the last drawn angle, -180 to 180 */
            float diff = fmodf(angle - lastDrawn + 540.0f, 360.0f) - 180.0f;

            /* Only redraw if it moved more than 2 degrees, to stop jitter */
            if (!drawn || fabsf(diff) > 2.0f)
            {
                IMUPointFinder_DrawArrow(angle);
                lastDrawn = angle;
                drawn = 1;
            }
        }

        HAL_Delay(50);
    }
}
