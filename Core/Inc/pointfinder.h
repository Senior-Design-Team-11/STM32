#ifndef POINTFINDER_H
#define POINTFINDER_H

#include "main.h"

/*
 * Direction to the item in degrees (0 = north, 90 = east).
 *
 * TODO: There is no tag-locating hardware yet, so for testing
 * the item is always due north. Replace this with the real
 * bearing once the locating hardware is added.
 */
#define POINTFINDER_TEST_BEARING  0.0f

/* How often to update the arrow, in milliseconds */
#define POINTFINDER_UPDATE_MS     100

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
