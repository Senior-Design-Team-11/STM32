#ifndef IMU_POINT_FINDER_H
#define IMU_POINT_FINDER_H

/* A position. x = east, y = north (or x = longitude, y = latitude) */
typedef struct
{
    float x;
    float y;
} PF_Point;

/*
 * Angle to draw the arrow at, in degrees.
 * 0 = top of the screen, 90 = right, clockwise.
 */
float IMUPointFinder_GetAngle(PF_Point self, PF_Point target, float heading);

/* Draw the arrow at angle_deg, erasing the previous one */
void IMUPointFinder_DrawArrow(float angle_deg);

/*
 * Read the BNO055 heading and keep the arrow pointed at target.
 * Needs the BNO055 wired to I2C1 (SDA = D14, SCL = D15).
 * Runs forever and never returns.
 */
void IMUPointFinder_Run(PF_Point self, PF_Point target);

#endif
