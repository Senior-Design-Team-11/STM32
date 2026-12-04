#ifndef POINTFINDER_H
#define POINTFINDER_H

#include "main.h"

/* How often to read the IMU and move the arrow, in milliseconds */
#define POINTFINDER_UPDATE_MS     20

/*
 * How far the arrow moves toward the new heading on each
 * update, from 0 to 1. 1 = jump straight there (no smoothing).
 * Smaller = smoother, but the arrow takes longer to catch up.
 */
#define POINTFINDER_SMOOTHING     0.3f

/*
 * Start the BNO055. Call once after Scanner_Init().
 * Takes about 1 second. Returns HAL_OK if the IMU was found.
 */
HAL_StatusTypeDef PointFinder_Init(void);

/*
 * Read the IMU heading and point the Finding screen's arrow
 * at the item. Call this over and over from the main loop.
 */
void PointFinder_Update(void);

#endif
