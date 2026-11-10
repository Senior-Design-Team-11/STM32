#ifndef DISPLAY_TESTS_H
#define DISPLAY_TESTS_H

#include <stdint.h>

/*
 * Fill the screen red, yellow, green, then blue,
 * holding each color for delay_ms milliseconds.
 * Runs through the colors once and returns.
 */
void DisplayTest_ColorCycle(uint32_t delay_ms);

/*
 * Touch the screen to draw white lines.
 * Needs the touch controller wired to I2C1 (SDA = D14, SCL = D15).
 * Runs forever and never returns.
 */
void DisplayTest_TouchDraw(void);

/*
 * Print everything the BNO055 measures to the serial terminal.
 * Needs the BNO055 wired to I2C1 (SDA = D14, SCL = D15).
 * Runs forever and never returns.
 */
void DisplayTest_IMU(void);

#endif
